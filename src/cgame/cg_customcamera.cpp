// The cameras that scripts and traversals give to a player, on the client. The server tells which one is at the top of a
// player's stack; this moves the view there and back.

#include "cg_local.h"
#include "cg_math.h"
#include "cg_text.h"

#include "bgame/bg_customcamera.h"
#include "xanim/xanim_math.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace qos
{

using namespace bg_math;

static CustomCameraClientData s_clientCameras[MAX_CLIENTS][CUSTOM_CAMERA_STACK_COUNT]; // 0x12B2AD30

// How far each value still is on its way. From 0x12A86D30
static struct
{
    CustomCameraBlend view, fov, dof;
    float fromOrigin[3], fromAngles[3];
    float fromFov;
    float fromDof[6];
} s_cameraBlends;

void CG_InitCustomCameras()
{
    for (auto &stacks : s_clientCameras)
    {
        for (CustomCameraClientData &data : stacks)
            data = {};
    }
    s_cameraBlends = {};
}

static const CustomCameraClientData &GetCamera(const playerState_t *ps)
{
    return s_clientCameras[ps->clientNum][CUSTOM_CAMERA_STACK_NORMAL];
}

// ---- the server command ----

struct CameraCommandReader // my name
{
    int32_t arg = 1;

    int32_t Int() { return CG_ArgvInt(arg++); }
    float Float() { return (float)std::atof(CG_Argv(arg++)); }
    void Vector(float *out)
    {
        for (int32_t i = 0; i < 3; ++i)
            out[i] = Float();
    }
    // The times, then whether it is a new change and since when.
    void Lerp(CustomCameraLerp *lerp, CustomCameraBlend *blend)
    {
        const CustomCameraLerp given = { Float(), Float(), Float() };
        if (given.time >= 0.0f)
            lerp->time = blend->lerp.time = given.time;
        if (given.accel >= 0.0f)
            lerp->accel = blend->lerp.accel = given.accel;
        if (given.decel >= 0.0f)
            lerp->decel = blend->lerp.decel = given.decel;
        if (Int())
            blend->id = Int();
    }
};

// Server command T. jb_mp_s: 0x10188700
void CG_CustomCameraServerCommand(int32_t localClientNum)
{
    CameraCommandReader reader;
    const int32_t clientNum = reader.Int();
    const int32_t stack = reader.Int();
    if (clientNum < 0 || clientNum >= com_playerSlots || stack < 0 || stack >= CUSTOM_CAMERA_STACK_COUNT)
        return;
    CustomCameraClientData &data = s_clientCameras[clientNum][stack];
    CustomCameraView &view = data.view;
    view.viewType = reader.Int();
    view.entity = reader.Int();
    view.lookAtEntity = reader.Int();
    reader.Vector(view.lookAtOffset);
    if (reader.Int())
    {
        reader.Vector(view.origin);
        reader.Vector(view.angles);
        reader.Lerp(&view.lerp, &data.blend);
    }
    if (reader.Int())
    {
        for (float &value : view.dof)
            value = reader.Float();
        reader.Lerp(&view.dofLerp, &data.dofBlend);
    }
    if (reader.Int())
    {
        view.fov = reader.Float();
        reader.Lerp(&view.fovLerp, &data.fovBlend);
    }
    if (reader.Int())
        view.frozen = reader.Int();
}

// ---- the view ----

// The way back to the player counts too. jb_mp_s: 0x10188F70
bool CG_CustomCameraActive()
{
    const CustomCameraClientData &data = GetCamera(&cg.predictedPlayerState);
    return data.view.viewType || s_cameraBlends.view.fraction > 0.0f || s_cameraBlends.view.id != data.blend.id;
}

// true: a new change begins, from what is seen now. jb_mp_s: 0x10189A30
static bool UpdateBlend(CustomCameraBlend *blend, const CustomCameraBlend &wanted)
{
    constexpr float MIN_TIME = 0.0099999998f;
    const bool isNew = blend->id != wanted.id;
    if (isNew)
    {
        blend->id = wanted.id;
        blend->fraction = wanted.lerp.time > MIN_TIME ? 1.0f : 0.0f;
        blend->elapsed = 0.0f;
        blend->lerp = wanted.lerp;
    }
    if (blend->fraction > 0.0f)
    {
        blend->fraction = 0.0f;
        if (blend->lerp.time > MIN_TIME)
        {
            blend->elapsed = (float)((cg.time - cg.oldTime) * 0.001000000047497451 + blend->elapsed);
            blend->fraction = 1.0f - CustomCamera_GetLerpFraction(blend->elapsed, blend->lerp);
        }
    }
    return isNew;
}

// fraction of the way from angles to other. jb_mp_s: 0x1018A0B0, 0x1026AA70
static void LerpViewAngles(const float *angles, const float *other, float fraction, float *out)
{
    float axis[3][3], from[4], to[4], quat[4];
    AnglesToAxis(angles, axis);
    anim_math::AxisToQuat(axis, from);
    AnglesToAxis(other, axis);
    anim_math::AxisToQuat(axis, to);
    double dot = (double)from[0] * to[0] + (double)from[1] * to[1] + (double)from[2] * to[2] + (double)from[3] * to[3];
    const double sign = dot < 0.0 ? -1.0 : 1.0;
    dot *= sign;
    double fromPart = 1.0 - fraction, toPart = fraction;
    if (dot <= 0.9900000095367432)
    {
        const double angle = std::acos(dot);
        fromPart = std::sin(fromPart * angle) / std::sin(angle);
        toPart = std::sin(toPart * angle) / std::sin(angle);
    }
    double lengthSq = 0.0;
    for (int32_t i = 0; i < 4; ++i)
    {
        quat[i] = (float)(from[i] * fromPart + to[i] * toPart * sign);
        lengthSq += (double)quat[i] * quat[i];
    }
    if (lengthSq > 0.0)
    {
        for (float &value : quat)
            value = (float)(value / std::sqrt(lengthSq));
    }
    anim_math::ConvertQuatToMat(quat, 2.0f, axis);
    AxisToAngles(axis, out);
}

// origin and angles: the view of the player, then that of the camera. jb_mp_s: 0x1018D020, 0x1018CA80
void CG_CustomCameraCalcView(const playerState_t *ps, float *origin, float *angles)
{
    const CustomCameraClientData &data = GetCamera(ps);
    customCameraView_t &seen = cg.playerCamera;
    if (!data.view.frozen)
    {
        if (UpdateBlend(&s_cameraBlends.view, data.blend))
        {
            Vec3Copy(seen.origin, s_cameraBlends.fromOrigin);
            Vec3Copy(seen.angles, s_cameraBlends.fromAngles);
        }
        const CustomCameraInput input = { [](int32_t entnum, float *entOrigin, float *entAngles) {
                                             return cgi.getEntityPose(entnum, entOrigin, entAngles);
                                         },
            origin, angles, seen.angles };
        float newOrigin[3], newAngles[3];
        CustomCamera_CalculateViewInternal(data.view, input, newOrigin, newAngles);
        const float fraction = s_cameraBlends.view.fraction;
        if (fraction > 0.0f)
        {
            for (int32_t i = 0; i < 3; ++i)
                newOrigin[i] = LerpFloat(newOrigin[i], s_cameraBlends.fromOrigin[i], fraction);
            LerpViewAngles(newAngles, s_cameraBlends.fromAngles, fraction, newAngles);
        }
        Vec3Copy(newOrigin, seen.origin);
        Vec3Copy(newAngles, seen.angles);
    }
    Vec3Copy(seen.origin, origin);
    Vec3Copy(seen.angles, angles);
}

// fov: that of the player. 0: the camera has none. jb_mp_s: 0x10189B10
float CG_CustomCameraCalcFov(float fov)
{
    const CustomCameraClientData &data = GetCamera(&cg.predictedPlayerState);
    if (UpdateBlend(&s_cameraBlends.fov, data.fovBlend))
        s_cameraBlends.fromFov = cg.fov;
    const float fraction = s_cameraBlends.fov.fraction;
    if (fraction <= 0.0f)
        return data.view.fov;
    return LerpFloat(data.view.fov > 0.0f ? data.view.fov : fov, s_cameraBlends.fromFov, fraction);
}

// A camera without a depth of field keeps that of the player. jb_mp_s: 0x10189B90
void CG_CustomCameraCalcDof()
{
    const CustomCameraClientData &data = GetCamera(&cg.predictedPlayerState);
    CgDepthOfField &dof = cg.refdef.dof;
    float *const values[6] = { &dof.nearStart, &dof.nearEnd, &dof.farStart, &dof.farEnd, &dof.nearBlur, &dof.farBlur };
    dof.viewModelStart = dof.viewModelEnd = 0.0f;
    if (UpdateBlend(&s_cameraBlends.dof, data.dofBlend))
    {
        const CgDepthOfField &seen = cg.playerCamera.dof;
        const float from[6] = { seen.nearStart, seen.nearEnd, seen.farStart, seen.farEnd, seen.nearBlur, seen.farBlur };
        std::copy(std::begin(from), std::end(from), s_cameraBlends.fromDof);
    }
    const float fraction = s_cameraBlends.dof.fraction;
    const bool hasOwn = std::any_of(std::begin(data.view.dof), std::end(data.view.dof), [](float value) { return value != 0.0f; });
    for (int32_t i = 0; i < 6; ++i)
    {
        const float target = hasOwn ? data.view.dof[i] : *values[i];
        *values[i] = fraction > 0.0f ? LerpFloat(target, s_cameraBlends.fromDof[i], fraction) : target;
    }
}

} // namespace qos
