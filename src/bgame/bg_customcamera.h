#pragma once

// The cameras that scripts and traversals give to a player, as far as the shared code knows them. The server keeps them
// (src/game/g_customcamera.cpp) and tells the client with server command T (src/cgame/cg_customcamera.cpp).

#include "qcommon/state_structs.h"

#include <cstddef>
#include <cstdint>

namespace qos
{

// The names are mine. One of securityCustomCamera_push is kept beside the normal ones, but no client looks at it.
enum CustomCameraStack : int32_t
{
    CUSTOM_CAMERA_STACK_NORMAL = 0,
    CUSTOM_CAMERA_STACK_SECURITY = 1,
    CUSTOM_CAMERA_STACK_COUNT = 2,
};

// The time of a change in seconds, and how much of it is spent with getting faster and slower. -1: not given
struct CustomCameraLerp // my name
{
    float time;
    float accel;
    float decel;
};

// CustomCameraView in the Wii build. The end of it is as in the asset CustomCamera.
struct CustomCameraView
{
    int32_t id = 0;       // 0: not in use
    int32_t viewType = 0; // CustomCameraViewType
    int32_t entity = ENTITYNUM_NONE;
    int32_t lookAtEntity = ENTITYNUM_NONE;
    float origin[3] = {}; // 0x10
    float angles[3] = {};
    float lookAtOffset[3] = {}; // 0x28
    CustomCameraLerp lerp = { 0.0f, -1.0f, -1.0f }; // 0x34
    float dof[6] = {}; // 0x40: near start and end, far start and end, near and far blur
    CustomCameraLerp dofLerp = { 0.0f, -1.0f, -1.0f }; // 0x58
    float fov = 0.0f; // 0x64
    CustomCameraLerp fovLerp = { 0.0f, -1.0f, -1.0f };
    int32_t frozen = 0; // 0x74
};
static_assert(sizeof(CustomCameraView) == 0x78);
static_assert(offsetof(CustomCameraView, dofLerp) == 0x58);

constexpr int32_t MAX_CUSTOM_CAMERAS = 16; // on one stack of a player

// Goes to 1 at the start of a change and then down to 0. From where it goes is kept beside it.
struct CustomCameraBlend // CustomCameraViewLerpData in the Wii build
{
    int32_t id = 0; // the server time of the change that it belongs to
    float fraction = 0.0f;
    float elapsed = 0.0f;
    CustomCameraLerp lerp = { 0.0f, 0.0f, 0.0f };
};

// The camera at the top of a player's stack. CustomCameraViewClientData in the Wii build. 0x12B2AD30
struct CustomCameraClientData
{
    CustomCameraView view;
    CustomCameraBlend blend; // 0x74 in the DLL: id and times of the last change
    CustomCameraBlend fovBlend;
    CustomCameraBlend dofBlend;
};

// Which parts of a camera a message carries.
struct CustomCameraParts // my name
{
    bool restart = true; // blend from what is seen now
    bool view = true;
    bool dof = true;
    bool fov = true;
    bool frozen = true;
};

// What the shared code asks of the server game and the client game. Only the server gets the first four.
struct BGCameraHooks // my name
{
    // They return or take the id of a camera; 0: it did not work.
    int32_t (*push)(const CustomCameraView &view, int32_t clientNum) = nullptr;
    // A camera of an asset, by the hash of its name. 0x1018BBD0
    int32_t (*pushExternal)(const char *fileName, uint32_t cameraName, int32_t clientNum) = nullptr;
    void (*pop)(int32_t id, int32_t clientNum) = nullptr;
    void (*freeze)(int32_t id, int32_t clientNum, bool frozen) = nullptr;
    bool (*isActive)(const playerState_t *ps, int32_t localClientNum) = nullptr; // 0x10188F70
    // CustomCamera_CalculateViewInternal
    void (*calculateView)(const playerState_t *ps, int32_t localClientNum, float *origin, float *angles) = nullptr;
};
extern BGCameraHooks bg_serverCameraHooks;
extern BGCameraHooks bg_clientCameraHooks;

inline const BGCameraHooks &BG_CameraHooks(int32_t localClientNum)
{
    return localClientNum < 0 ? bg_serverCameraHooks : bg_clientCameraHooks;
}

bool CustomCamera_IsActive(const playerState_t *ps, int32_t localClientNum); // my name

// How far a change is after some seconds, 0 to 1.
float CustomCamera_GetLerpFraction(float elapsed, const CustomCameraLerp &lerp);
// The times as they are sent: none is negative, and the two parts are not longer than the whole.
CustomCameraLerp CustomCamera_GetSentLerp(const CustomCameraLerp &wanted, const CustomCameraLerp &fallback);
void CustomCamera_SetClientData(CustomCameraClientData *data, const CustomCameraView &view, int32_t time,
    const CustomCameraParts &parts);

// Where a camera is. playerOrigin and playerAngles: the view without it. lastAngles: for a camera at the very place
// that it looks at.
struct CustomCameraInput // my name
{
    bool (*getEntityPose)(int32_t entnum, float *origin, float *angles);
    const float *playerOrigin;
    const float *playerAngles;
    const float *lastAngles;
};
void CustomCamera_CalculateViewInternal(const CustomCameraView &view, const CustomCameraInput &input, float *origin,
    float *angles);

} // namespace qos
