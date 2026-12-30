// The cameras of scripts and traversals: what server and client work out alike. In the DLL all of it is one file.

#include "bg_customcamera.h"

#include "bg_local.h"
#include "database/zone/load_fx.h"

#include <algorithm>
#include <cmath>

namespace qos
{

using namespace bg_math;

// Gets faster for accel seconds and slower for the last decel seconds. jb_mp_s: 0x101897F0
float CustomCamera_GetLerpFraction(float elapsed, const CustomCameraLerp &lerp)
{
    if (elapsed <= 0.0f)
        return 0.0f;
    if (elapsed >= lerp.time)
        return 1.0f;
    const double steady = (double)lerp.time - ((double)lerp.accel + lerp.decel);
    const double speed = 1.0 / (((double)lerp.accel + lerp.decel) * 0.5 + steady);
    const double slowdown = steady + lerp.accel; // when it begins
    double fraction;
    if (elapsed < lerp.accel)
        fraction = (double)elapsed * elapsed / (lerp.accel * 2.0) * speed;
    else if (elapsed <= slowdown)
        fraction = (elapsed - lerp.accel * 0.5) * speed;
    else if (lerp.decel > 0.0f)
        fraction = (elapsed - lerp.accel * 0.5 - (elapsed - slowdown) * (elapsed - slowdown) / (lerp.decel * 2.0)) * speed;
    else
        fraction = 1.0;
    return (float)std::clamp(fraction, 0.0, 1.0);
}

// From 0x1018A550
CustomCameraLerp CustomCamera_GetSentLerp(const CustomCameraLerp &wanted, const CustomCameraLerp &fallback)
{
    CustomCameraLerp lerp = { wanted.time < 0.0f ? fallback.time : wanted.time,
        wanted.accel < 0.0f ? fallback.accel : wanted.accel, wanted.decel < 0.0f ? fallback.decel : wanted.decel };
    if (lerp.time <= 0.0f)
        return lerp;
    if (lerp.accel < 0.0f && lerp.decel < 0.0f)
        lerp.accel = lerp.decel = lerp.time * 0.5f;
    else if (lerp.accel < 0.0f)
        lerp.accel = std::max(lerp.time - lerp.decel, 0.0f);
    else if (lerp.decel < 0.0f)
        lerp.decel = std::max(lerp.time - lerp.accel, 0.0f);
    const float sum = lerp.accel + lerp.decel;
    if (sum > lerp.time)
    {
        lerp.accel = lerp.accel / sum * lerp.time;
        lerp.decel = lerp.decel / sum * lerp.time;
    }
    return lerp;
}

// jb_mp_s: 0x101891E0
void CustomCamera_SetClientData(CustomCameraClientData *data, const CustomCameraView &view, int32_t time,
    const CustomCameraParts &parts)
{
    CustomCameraView &to = data->view;
    to.viewType = view.viewType;
    to.entity = view.entity;
    to.lookAtEntity = view.lookAtEntity;
    Vec3Copy(view.lookAtOffset, to.lookAtOffset);
    if (parts.view)
    {
        Vec3Copy(view.origin, to.origin);
        Vec3Copy(view.angles, to.angles);
        to.lerp = data->blend.lerp = view.lerp;
        if (parts.restart)
            data->blend.id = time;
    }
    if (parts.dof)
    {
        std::copy(std::begin(view.dof), std::end(view.dof), to.dof);
        to.dofLerp = data->dofBlend.lerp = view.dofLerp;
        if (parts.restart)
            data->dofBlend.id = time;
    }
    if (parts.fov)
    {
        to.fov = view.fov;
        to.fovLerp = data->fovBlend.lerp = view.fovLerp;
        if (parts.restart)
            data->fovBlend.id = time;
    }
    if (parts.frozen)
        to.frozen = view.frozen;
}

static void AddLocalOffset(const float *angles, const float *offset, float *origin)
{
    float forward[3], right[3], up[3];
    AngleVectors(angles, forward, right, up);
    for (int32_t i = 0; i < 3; ++i)
        origin[i] = (float)((double)origin[i] + forward[i] * offset[0] - right[i] * offset[1] + up[i] * offset[2]);
}

// The place of an entity, with an offset that turns with it. A player looks up and down without it.
// jb_mp_s: 0x101894B0
static void GetEntityView(const CustomCameraInput &input, int32_t entnum, const float *offset, float *origin, float *angles)
{
    if (!input.getEntityPose(entnum, origin, angles))
    {
        Vec3Copy(offset, origin);
        Vec3Set(angles, 0.0f, 0.0f, 0.0f);
        return;
    }
    if (entnum < com_playerSlots)
        angles[PITCH] = 0.0f;
    AddLocalOffset(angles, offset, origin);
}

// jb_mp_s: 0x10189F20
static void GetLookAtAngles(const CustomCameraInput &input, const CustomCameraView &view, const float *from, float *angles)
{
    float target[3], targetAngles[3], dir[3];
    GetEntityView(input, view.lookAtEntity, view.lookAtOffset, target, targetAngles);
    Vec3Sub(target, from, dir);
    if (Vec3Normalize(dir) > 0.0099999998f)
        vectoangles(dir, angles);
    else
        Vec3Copy(input.lastAngles, angles);
}

// jb_mp_s: 0x1018CA80, 0x1018C870
void CustomCamera_CalculateViewInternal(const CustomCameraView &view, const CustomCameraInput &input, float *origin,
    float *angles)
{
    static constexpr float none[3] = {};
    bool isRelative = true; // the angles are added to those of what it is tied to
    switch (view.viewType)
    {
    case CUSTOM_CAMERA_VIEW_WORLD:
        Vec3Copy(view.origin, origin);
        Vec3Copy(none, angles);
        break;
    case CUSTOM_CAMERA_VIEW_OFFSET:
    case CUSTOM_CAMERA_VIEW_OFFSET_ABS:
        Vec3Copy(input.playerOrigin, origin);
        Vec3Copy(input.playerAngles, angles);
        if (view.viewType == CUSTOM_CAMERA_VIEW_OFFSET)
            AddLocalOffset(angles, view.origin, origin);
        else
            Vec3Add(origin, view.origin, origin);
        break;
    case CUSTOM_CAMERA_VIEW_ENTITY:
        GetEntityView(input, view.entity, view.origin, origin, angles);
        break;
    case CUSTOM_CAMERA_VIEW_ENTITY_ABS:
        GetEntityView(input, view.entity, none, origin, angles);
        Vec3Add(origin, view.origin, origin);
        break;
    default:
        // SUQOS: DEVIATION - for the type vehicle_driver the DLL takes what is on the stack
        Vec3Copy(input.playerOrigin, origin);
        Vec3Copy(input.playerAngles, angles);
        isRelative = false;
        break;
    }
    if (!isRelative)
        return;
    if (view.lookAtEntity != ENTITYNUM_NONE)
        GetLookAtAngles(input, view, origin, angles);
    Vec3Add(angles, view.angles, angles);
}

} // namespace qos
