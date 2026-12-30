// The cameras of scripts and traversals on the server: a stack for each player. The clients hear of the camera at the top
// by server command T.

#include "g_local.h"

#include <script/scr_variable.h>

#include "bgame/bg_customcamera.h"
#include "bgame/bg_dvars.h"
#include "bgame/bg_local.h"
#include "bgame/bg_math.h"
#include "database/zone/load_fx.h"
#include "database/zone/zone_registry.h"

#include <cstring>
#include <string>

namespace qos
{

using namespace bg_math;

constexpr CustomCameraLerp CAMERA_LERP_NOT_GIVEN = { -1.0f, -1.0f, -1.0f };

struct CustomCameraViewStack // the name is from the Wii build
{
    CustomCameraView base; // without a camera: only its times are used, for the way back
    CustomCameraView views[MAX_CUSTOM_CAMERAS];
    int32_t count = 0;

    CustomCameraView &Top() { return count ? views[count - 1] : base; }
    CustomCameraView *Find(int32_t id)
    {
        for (int32_t i = count; id && i-- > 0;)
        {
            if (views[i].id == id)
                return &views[i];
        }
        return nullptr;
    }
};

static CustomCameraViewStack s_cameraStacks[MAX_CLIENTS][CUSTOM_CAMERA_STACK_COUNT]; // 0x12B26E90
static CustomCameraClientData s_serverCameras[MAX_CLIENTS][CUSTOM_CAMERA_STACK_COUNT];
static int32_t s_lastCameraId; // 0x11A76AE8

// ---- what the clients are told ----

// The camera at the top. wanted: other times than its own. jb_mp_s: 0x1018A550, 0x10130920
static void SendTopCamera(int32_t clientNum, int32_t stack, const CustomCameraParts &parts,
    const CustomCameraLerp &wanted = CAMERA_LERP_NOT_GIVEN)
{
    const CustomCameraView &view = s_cameraStacks[clientNum][stack].Top();
    CustomCamera_SetClientData(&s_serverCameras[clientNum][stack], view, level.time, parts);

    std::string text = "T";
    const auto addInt = [&text](int32_t value) { text += va(" %d", value); };
    const auto addFloats = [&text](const float *values, int32_t count) {
        for (int32_t i = 0; i < count; ++i)
            text += va(" %f", values[i]);
    };
    const auto addLerp = [&](const CustomCameraLerp &fallback) {
        const CustomCameraLerp lerp = CustomCamera_GetSentLerp(wanted, fallback);
        addFloats(&lerp.time, 1);
        addFloats(&lerp.accel, 1);
        addFloats(&lerp.decel, 1);
        addInt(parts.restart);
        if (parts.restart)
            addInt(level.time);
    };
    addInt(clientNum);
    addInt(stack);
    addInt(view.viewType);
    addInt(view.entity);
    addInt(view.lookAtEntity);
    addFloats(view.lookAtOffset, 3);
    addInt(parts.view);
    if (parts.view)
    {
        addFloats(view.origin, 3);
        addFloats(view.angles, 3);
        addLerp(view.lerp);
    }
    addInt(parts.dof);
    if (parts.dof)
    {
        addFloats(view.dof, 6);
        addLerp(view.fovLerp); // the DLL mixes these two up
    }
    addInt(parts.fov);
    if (parts.fov)
    {
        addFloats(&view.fov, 1);
        addLerp(view.dofLerp);
    }
    addInt(parts.frozen);
    if (parts.frozen)
        addInt(view.frozen);
    gi.sendServerCommand(-1, 1, text.c_str());
}

// ---- the stacks ----

// jb_mp_s: 0x1018B010
static int32_t CustomCamera_Push(const CustomCameraView &view, int32_t clientNum, int32_t stackIndex)
{
    CustomCameraViewStack &stack = s_cameraStacks[clientNum][stackIndex];
    if (!view.viewType || stack.count >= MAX_CUSTOM_CAMERAS)
        return 0;
    if (++s_lastCameraId <= 0)
        s_lastCameraId = 1;
    CustomCameraView &top = stack.views[stack.count++];
    top = view;
    top.id = s_lastCameraId;
    SendTopCamera(clientNum, stackIndex, {});
    return s_lastCameraId;
}

// lerp: for the way to the camera below, or back to the player. jb_mp_s: 0x1018AF00, 0x10130710
static bool CustomCamera_Pop(int32_t id, int32_t clientNum, int32_t stackIndex, const CustomCameraLerp &lerp)
{
    CustomCameraViewStack &stack = s_cameraStacks[clientNum][stackIndex];
    CustomCameraView *const view = stack.Find(id);
    if (!view)
        return false;
    for (CustomCameraView *next = view; next < &stack.views[stack.count - 1]; ++next)
        next[0] = next[1];
    stack.views[--stack.count] = {};
    CustomCameraView &top = stack.Top();
    if (lerp.time >= 0.0f)
        top.lerp = top.dofLerp = top.fovLerp = lerp;
    else if (!stack.count)
        top.lerp = top.dofLerp = top.fovLerp = { 0.5f, -1.0f, -1.0f };
    SendTopCamera(clientNum, stackIndex, {});
    return true;
}

// Only the normal cameras can stand still. jb_mp_s: 0x1018AEB0, 0x1018AE50
static bool CustomCamera_Freeze(int32_t id, int32_t clientNum, int32_t frozen)
{
    CustomCameraView *const view = s_cameraStacks[clientNum][CUSTOM_CAMERA_STACK_NORMAL].Find(id);
    if (!view)
        return false;
    view->frozen = frozen;
    SendTopCamera(clientNum, CUSTOM_CAMERA_STACK_NORMAL, { false, false, false, false, true });
    return true;
}

// ---- cameras of a file ----

// The asset has the name of the file without folder and extension. jb_mp_s: 0x10159100, 0x10159030
static const CustomCamera *CustomCamera_GetExternal(const char *fileName, uint32_t cameraName)
{
    std::string name = fileName;
    name.erase(0, name.find_last_of("/\\") + 1);
    name.erase((std::min)(name.rfind('.'), name.size()));
    if (!cameraName)
        cameraName = BG_StringHashValue(name.c_str());
    const auto *const list = (const CustomCameraList *)DB_FindXAssetHeader(ASSET_TYPE_CUSTOM_CAMERA, name.c_str(), false);
    for (int32_t i = 0; list && i < list->cameraCount; ++i)
    {
        const char *const text = list->cameras[i].name;
        if ((text ? BG_StringHashValue(text) : 0) == cameraName)
            return &list->cameras[i];
    }
    return nullptr;
}

static int32_t GetNamedEntity(const char *name, int32_t clientNum, int32_t fallback)
{
    if (!name || !name[0])
        return fallback;
    if (!_stricmp(name, "*player"))
        return clientNum;
    const scrString_t targetname = SL_FindString(name);
    for (int32_t i = 0; targetname && i < level.num_entities; ++i)
    {
        if (g_entities[i].targetname == targetname)
            return g_entities[i].s.number;
    }
    return fallback;
}

// jb_mp_s: 0x1018BAA0
static CustomCameraView GetExternalView(const CustomCamera &camera, int32_t clientNum)
{
    CustomCameraView view;
    view.viewType = camera.viewType;
    view.entity = GetNamedEntity(camera.entityName, clientNum, ENTITYNUM_NONE);
    view.lookAtEntity = GetNamedEntity(camera.lookAtEntityName, clientNum, ENTITYNUM_NONE);
    Vec3Copy(camera.origin, view.origin);
    Vec3Copy(camera.angles, view.angles);
    Vec3Copy(camera.lookAtOffset, view.lookAtOffset);
    view.lerp = { camera.lerpTime, camera.lerpAccelTime, camera.lerpDecelTime };
    const float dof[6] = { camera.dofNearStart, camera.dofNearEnd, camera.dofFarStart, camera.dofFarEnd,
        camera.dofNearBlur, camera.dofFarBlur };
    std::memcpy(view.dof, dof, sizeof(view.dof));
    view.dofLerp = { camera.dofLerpTime, camera.dofLerpAccelTime, camera.dofLerpDecelTime };
    view.fov = camera.fov;
    view.fovLerp = { camera.fovLerpTime, camera.fovLerpAccelTime, camera.fovLerpDecelTime };
    return view;
}

// jb_mp_s: 0x1018BBD0
static int32_t CustomCamera_PushExternal(const char *fileName, uint32_t cameraName, int32_t clientNum)
{
    const CustomCamera *const camera = CustomCamera_GetExternal(fileName, cameraName);
    return camera ? CustomCamera_Push(GetExternalView(*camera, clientNum), clientNum, CUSTOM_CAMERA_STACK_NORMAL) : 0;
}

// ---- the script methods ----

// They read optional parameters one after the other: an undefined one is passed over only where it says so.
struct CameraParams // my name
{
    uint32_t index = 0;

    bool HasNext() const { return Scr_GetNumParam() > index; }

    // jb_mp_s: 0x1018B2C0
    void Entity(int32_t *entnum, int32_t fallback, bool isNeeded)
    {
        *entnum = fallback;
        if (!HasNext())
            return;
        if (Scr_GetType(index) == VAR_POINTER && Scr_GetPointerType(index) == VAR_ENTITY)
            *entnum = Scr_GetEntity(index++)->s.number;
        else if (Scr_GetType(index) != VAR_UNDEFINED && isNeeded)
            Scr_ParamError(index, "Not an entity");
    }
    // jb_mp_s: 0x1018B3B0
    void Vector(float *out, const float *fallback)
    {
        if (HasNext() && Scr_GetType(index) == VAR_VECTOR)
            Scr_GetVector(index++, out);
        else
            Vec3Copy(fallback, out);
    }
    // jb_mp_s: 0x1018B340
    float Float(float fallback)
    {
        if (!HasNext())
            return fallback;
        if (Scr_GetType(index) == VAR_FLOAT)
            return Scr_GetFloat(index++);
        // The DLL means to allow whole numbers, but asks this for them. It ends the script for all but an object.
        Scr_GetPointerType(index);
        Scr_ParamError(index, "Not a float");
        return fallback;
    }
    // jb_mp_s: 0x1018BDB0
    const char *String(const char *fallback)
    {
        if (!HasNext())
            Scr_Error("No CustomCamera view type passed in");
        if (Scr_GetType(index) != VAR_STRING)
        {
            Scr_ParamError(index, "Not a string");
            return fallback;
        }
        return Scr_GetString(index++);
    }
    CustomCameraLerp Lerp(const CustomCameraLerp &fallback)
    {
        CustomCameraLerp lerp;
        lerp.time = Float(fallback.time);
        lerp.accel = Float(fallback.accel);
        lerp.decel = Float(fallback.decel);
        return lerp;
    }
};

static bool HasEntity(int32_t viewType)
{
    return viewType >= CUSTOM_CAMERA_VIEW_ENTITY && viewType <= CUSTOM_CAMERA_VIEW_VEHICLE_DRIVER;
}

// jb_mp_s: 0x1018BE50, 0x1018BCE0
static CustomCameraView LoadViewFromScript(uint32_t firstParam, int32_t clientNum)
{
    static constexpr const char *typeNames[CUSTOM_CAMERA_VIEW_COUNT] = { "none", "world", "offset", "offset_abs", "entity",
        "entity_abs", "vehicle_driver", "external" }; // 0x10552F44
    CameraParams params{ firstParam };
    const char *const typeName = params.String("");
    CustomCameraView view;
    for (int32_t i = 0; i < CUSTOM_CAMERA_VIEW_COUNT; ++i)
    {
        if (!_stricmp(typeName, typeNames[i]))
            view.viewType = i;
    }
    if (!view.viewType)
        Scr_Error(va("Unknown CustomCamera view type '%s'", typeName));

    if (view.viewType == CUSTOM_CAMERA_VIEW_EXTERNAL)
    {
        const std::string file = params.String("");
        const std::string name = params.String(file.c_str());
        const CustomCamera *const camera = CustomCamera_GetExternal(name.c_str(), BG_StringHashValue(name.c_str()));
        const CustomCamera *const found = camera ? camera
            : CustomCamera_GetExternal(file.c_str(), BG_StringHashValue(name.c_str()));
        if (!found)
            Scr_Error(va("External Custom camera '%s'::'%s' not found", file.c_str(), name.c_str()));
        view = GetExternalView(*found, clientNum);
        if (HasEntity(view.viewType))
            params.Entity(&view.entity, view.entity, true);
        params.Entity(&view.lookAtEntity, view.lookAtEntity, false);
        params.Vector(view.origin, found->origin);
        params.Vector(view.angles, found->angles);
        params.Vector(view.lookAtOffset, found->lookAtOffset);
        const CustomCameraLerp own = view.lerp;
        view.lerp = params.Lerp(own);
        if (view.lerp.time < 0.0f)
            view.lerp.time = own.time;
        if (view.lerp.accel < 0.0f)
            view.lerp.accel = own.accel;
        if (view.lerp.decel < 0.0f)
            view.lerp.decel = own.decel;
        return view;
    }

    static constexpr float none[3] = {};
    if (HasEntity(view.viewType))
        params.Entity(&view.entity, ENTITYNUM_NONE, true);
    params.Entity(&view.lookAtEntity, ENTITYNUM_NONE, false);
    params.Vector(view.origin, none);
    params.Vector(view.angles, none);
    params.Vector(view.lookAtOffset, none);
    view.lerp = view.dofLerp = view.fovLerp = params.Lerp({ 0.5f, -1.0f, -1.0f });
    return view;
}

static int32_t GetCameraId(const char *noneText, bool allowNone = false)
{
    if (!Scr_GetNumParam())
        Scr_Error(noneText);
    if (Scr_GetType(0) != VAR_INTEGER && Scr_GetType(0) != VAR_FLOAT)
        Scr_ParamError(0, "Not a CustomCamera ID");
    const int32_t id = Scr_GetInt(0);
    if (!id && !allowNone)
        Scr_ParamError(0, "Invalid CustomCamera ID passed in");
    return id;
}

// The two kinds of cameras have the same methods. All give the id back, or 0. jb_mp_s: 0x1018C330
template <int32_t Stack>
void ScrCmd_CustomCamera_Push(scr_entref_t entref)
{
    const int32_t clientNum = GetPlayerEntity(entref)->client->ps.clientNum;
    const int32_t id = CustomCamera_Push(LoadViewFromScript(0, clientNum), clientNum, Stack);
    if (!id)
    {
        int32_t used = 0;
        for (const auto &stacks : s_cameraStacks)
            for (const CustomCameraViewStack &stack : stacks)
                used += stack.count;
        // The DLL keeps 96 views for all players together
        Scr_Error(va("Could not push CustomCamera view (stack: %d/%d, pool: %d/%d)",
            s_cameraStacks[clientNum][Stack].count, MAX_CUSTOM_CAMERAS, used, 96));
    }
    Scr_AddInt(id);
}

// jb_mp_s: 0x1018B8D0
template <int32_t Stack>
void ScrCmd_CustomCamera_Pop(scr_entref_t entref)
{
    const int32_t clientNum = GetPlayerEntity(entref)->client->ps.clientNum;
    const int32_t id = GetCameraId("No CustomCamera ID passed in", true);
    const auto time = [](uint32_t index) { return Scr_GetNumParam() > index ? Scr_GetFloat(index) : -1.0f; };
    const CustomCameraLerp lerp = { time(1), time(2), time(3) };
    Scr_AddInt(CustomCamera_Pop(id, clientNum, Stack, lerp) ? id : 0);
}

// jb_mp_s: 0x1018C230, 0x1018ADD0
template <int32_t Stack>
void ScrCmd_CustomCamera_Change(scr_entref_t entref)
{
    const int32_t clientNum = GetPlayerEntity(entref)->client->ps.clientNum;
    const int32_t id = GetCameraId("No CustomCamera ID passed in");
    CustomCameraView *const view = s_cameraStacks[clientNum][Stack].Find(id);
    if (!view)
        Scr_Error("Could not find CustomCamera ID to change");
    *view = LoadViewFromScript(1, clientNum);
    view->id = id;
    SendTopCamera(clientNum, Stack, {});
    Scr_AddInt(id);
}

// jb_mp_s: 0x1018B420, 0x1018ACB0
template <int32_t Stack>
void ScrCmd_CustomCamera_SetFov(scr_entref_t entref)
{
    const int32_t clientNum = GetPlayerEntity(entref)->client->ps.clientNum;
    const int32_t id = GetCameraId("No CustomCamera ID passed in");
    CameraParams params{ 1 };
    const float fov = params.Float(0.0f);
    const CustomCameraLerp lerp = params.Lerp(CAMERA_LERP_NOT_GIVEN);
    CustomCameraView *const view = s_cameraStacks[clientNum][Stack].Find(id);
    if (!view)
        Scr_Error("Could not find CustomCamera ID to set fov");
    view->fov = fov;
    SendTopCamera(clientNum, Stack, { true, false, false, true, false }, lerp);
    Scr_AddInt(id);
}

// jb_mp_s: 0x1018B580, 0x1018AD10
template <int32_t Stack>
void ScrCmd_CustomCamera_SetDoF(scr_entref_t entref)
{
    const int32_t clientNum = GetPlayerEntity(entref)->client->ps.clientNum;
    const int32_t id = GetCameraId("No CustomCamera ID passed in");
    CameraParams params{ 1 };
    float dof[6];
    for (float &value : dof)
        value = params.Float(0.0f);
    dof[4] = std::fmax(dof[4], 4.0f);
    dof[5] = std::fmax(dof[5], 0.0f);
    const CustomCameraLerp lerp = params.Lerp(CAMERA_LERP_NOT_GIVEN);
    CustomCameraView *const view = s_cameraStacks[clientNum][Stack].Find(id);
    if (!view)
        Scr_Error("Could not find CustomCamera ID to set DoF");
    std::memcpy(view->dof, dof, sizeof(view->dof));
    SendTopCamera(clientNum, Stack, { true, false, true, false, true }, lerp);
    Scr_AddInt(id);
}

// jb_mp_s: 0x1018B800
void ScrCmd_CustomCamera_Freeze(scr_entref_t entref)
{
    const int32_t clientNum = GetPlayerEntity(entref)->client->ps.clientNum;
    if (!Scr_GetNumParam())
        Scr_Error("Could not find CustomCamera ID to Freeze");
    const int32_t id = Scr_GetInt(0);
    Scr_AddInt(CustomCamera_Freeze(id, clientNum, Scr_GetNumParam() > 1 ? Scr_GetInt(1) : 1) ? id : 0);
}

// jb_mp_s: 0x1018B770
void ScrCmd_CustomCamera_UnFreeze(scr_entref_t entref)
{
    const int32_t clientNum = GetPlayerEntity(entref)->client->ps.clientNum;
    if (!Scr_GetNumParam())
        Scr_Error("Could not find CustomCamera ID to UnFreeze");
    const int32_t id = Scr_GetInt(0);
    Scr_AddInt(CustomCamera_Freeze(id, clientNum, 0) ? id : 0);
}

// Gives back what was set before. jb_mp_s: 0x1018AC30
void ScrCmd_CustomCamera_CheckCollisions(scr_entref_t)
{
    const bool before = bgv.bg_customCameraCollision.enabled;
    gi.dvarSet("bg_customCameraCollision", !Scr_GetNumParam() || Scr_GetInt(0) ? "1" : "0");
    Scr_AddInt(before);
}

template void ScrCmd_CustomCamera_Push<0>(scr_entref_t);
template void ScrCmd_CustomCamera_Push<1>(scr_entref_t);
template void ScrCmd_CustomCamera_Pop<0>(scr_entref_t);
template void ScrCmd_CustomCamera_Pop<1>(scr_entref_t);
template void ScrCmd_CustomCamera_Change<0>(scr_entref_t);
template void ScrCmd_CustomCamera_Change<1>(scr_entref_t);
template void ScrCmd_CustomCamera_SetFov<0>(scr_entref_t);
template void ScrCmd_CustomCamera_SetFov<1>(scr_entref_t);
template void ScrCmd_CustomCamera_SetDoF<0>(scr_entref_t);
template void ScrCmd_CustomCamera_SetDoF<1>(scr_entref_t);

// ---- for the traversals ----

static bool GetEntityPose(int32_t entnum, float *origin, float *angles)
{
    if (entnum < 0 || entnum >= level.num_entities || !g_entities[entnum].r.inuse)
        return false;
    Vec3Copy(g_entities[entnum].r.currentOrigin, origin);
    Vec3Copy(g_entities[entnum].r.currentAngles, angles);
    return true;
}

static void CalculateView(const playerState_t *ps, int32_t, float *origin, float *angles)
{
    float playerOrigin[3], anchor[3], forward[3], right[3], up[3];
    AngleVectors(ps->viewangles, forward, right, up);
    if (ps->coverState.flags & COVER_IN_COVER)
        gi.getCoverView(ps, forward, right, up, playerOrigin, anchor);
    else
        G_GetPlayerViewOrigin(ps, playerOrigin);
    static constexpr float noAngles[3] = {};
    const CustomCameraInput input = { GetEntityPose, playerOrigin, ps->viewangles, noAngles };
    CustomCamera_CalculateViewInternal(s_serverCameras[ps->clientNum][CUSTOM_CAMERA_STACK_NORMAL].view, input, origin,
        angles);
}

// From G_InitGame, 0x101ACFFC
void G_InitCustomCameras()
{
    for (int32_t i = 0; i < MAX_CLIENTS; ++i)
    {
        for (int32_t stack = 0; stack < CUSTOM_CAMERA_STACK_COUNT; ++stack)
        {
            // SUQOS: DEVIATION - the DLL tells the clients about every stack. With 63 players these are too many
            // commands, and a client begins without cameras.
            const bool wasUsed = s_serverCameras[i][stack].view.viewType != 0;
            s_cameraStacks[i][stack] = {};
            s_serverCameras[i][stack] = {};
            if (wasUsed)
                SendTopCamera(i, stack, {}, { 0.0f, -1.0f, -1.0f });
        }
    }
    s_lastCameraId = 0;
    bg_serverCameraHooks.push = [](const CustomCameraView &view, int32_t clientNum) {
        return CustomCamera_Push(view, clientNum, CUSTOM_CAMERA_STACK_NORMAL);
    };
    bg_serverCameraHooks.pushExternal = CustomCamera_PushExternal;
    bg_serverCameraHooks.pop = [](int32_t id, int32_t clientNum) {
        CustomCamera_Pop(id, clientNum, CUSTOM_CAMERA_STACK_NORMAL, CAMERA_LERP_NOT_GIVEN);
    };
    bg_serverCameraHooks.freeze = [](int32_t id, int32_t clientNum, bool frozen) { CustomCamera_Freeze(id, clientNum, frozen); };
    bg_serverCameraHooks.isActive = [](const playerState_t *ps, int32_t) {
        return s_serverCameras[ps->clientNum][CUSTOM_CAMERA_STACK_NORMAL].view.viewType != 0;
    };
    bg_serverCameraHooks.calculateView = CalculateView;
}

} // namespace qos
