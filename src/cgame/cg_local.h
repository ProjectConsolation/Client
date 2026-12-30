#pragma once

// The state of the client game (cgame/cg_local.h and cgame_mp/cg_local_mp.h of the original). Offsets in comments are
// those of the DLL: cg at 0x129FE8C0 (0x887D0 bytes), cgs at 0x113F5F90 (0x4CD4), cg_entities at 0x113FFEC0 (0x230
// each), cg_weaponsArray at 0x113F2638 (0x38 each).

#include "cg_dvars.h"
#include "cg_import.h"

#include "bgame/bg_public.h"
#include "database/zone/load_fx.h"
#include "database/zone/load_render.h"
#include "database/zone/load_weapon.h"
#include "qcommon/cm_surfaceflags.h" // SURF_TYPE_FLESH
#include "qcommon/com_configstrings.h"
#include "qcommon/state_structs.h"
#include "xanim/dobj.h"

#include <cstddef>
#include <cstdint>

namespace qos
{

struct FxEffect;
struct Ragdoll; // of the physics

constexpr int32_t SOLID_BMODEL = 0xFFFFFF; // entityState_t::solid of a brush model
constexpr int32_t MAX_GAME_MODELS = 256;
constexpr int32_t MAX_GAME_EFFECTS = 120;
constexpr int32_t MAX_SOUND_ALIASES = 256;
constexpr uint32_t EF_NODRAW = 0x20; // entity flag: not drawn
constexpr int32_t MAX_CUSTOM_EFFECTS = 8;
constexpr int32_t TEAM_CHAT_LINES = 8;
constexpr int32_t TEAM_CHAT_LINE_SIZE = 160;
constexpr int32_t SCR_SOUND_SURFACES = 31;
constexpr int32_t CG_MAX_SHOCKS = 16;

// Com_Printf channels
constexpr int32_t CON_CHANNEL_CLIENT = 14;
constexpr int32_t CON_CHANNEL_SYSTEM = 16;
constexpr int32_t CON_CHANNEL_EVENTS = 21;
constexpr int32_t CON_CHANNEL_PLAYERWEAP = 17;

// ---- entities ----

struct CEntPlayerInfo
{
    const void *control; // clientControllers_t
    uint8_t tag[6];
};
struct CEntTurretInfo // 0x24 bytes in the DLL, where viewAngles lies over pitch
{
    const float *viewAngles; // the angles of the view while the player uses it, else null
    float pitch;
    float yaw;
    float barrelPitch;   // 0x40
    uint8_t playerUsing; // 0x44
    uint8_t tag_pivot;
    uint8_t tag_aim;
    uint8_t tag_flash;
};
struct CEntFx
{
    int32_t triggerTime;
    FxEffect *effect;
};
union CEntPoseInfo // 0x24 bytes in the DLL
{
    CEntPlayerInfo player;
    CEntTurretInfo turret;
    CEntFx fx;
    int32_t data[9];
};

// How the entity is drawn now.
struct cpose_t
{
    uint16_t lightingHandle;
    uint8_t eType;
    uint8_t localClientNum;
    int32_t cullIn; // 0: not drawn yet, 2: in the view last frame
    float origin[3];
    float angles[3]; // 0x14
    int32_t unknown_20; // 0x20: 1 after a reset
    uint8_t isRagdoll;  // 0x24
    uint8_t hasPhysJoints; // 0x25: my name; the two objects below exist
    Ragdoll *ragdoll;       // 0x28
    Ragdoll *killcamRagdoll; // 0x2C: that of the followed player in the kill cam
    intptr_t physObjId; // 0x30: 0 none, -1 failed
    uint8_t unknown_34;
    CEntPoseInfo info; // 0x38
};

struct centity_t
{
    cpose_t pose;
    LerpEntityState currentState; // 0x5C
    int32_t unknown_D8[2];
    entityState_t nextState;      // 0xE0
    bool nextValid;               // 0x1FC
    bool bMuzzleFlash;
    bool bTrailMade;
    int32_t lastBeepTime; // 0x200: my name; of a proximity mine or a cooked grenade
    bool projActivated;   // 0x204: my name; the effect of its start was played
    int32_t unknown_208;
    int32_t previousEventSequence; // 0x20C
    int32_t miscTime;
    float lightingOrigin[3]; // 0x214
    XAnimTree_s *tree;       // 0x220
    void *destructible;      // 0x224: my name; what the hits on a destructible model did
    int32_t unknown_228[2];
};
static_assert(sizeof(LerpEntityState) == 0x7C);

// ---- effects of the view ----

struct viewDamage_t
{
    int32_t time;
    int32_t duration;
    float yaw;
};

// What the view model remembers of the last frames (CG_CalculateWeaponPosition).
struct playerEntity_t // 0x5C
{
    float fLastWeaponPosFrac;
    int32_t bPositionToADS;
    int32_t unknown_08[7];
    float vPositionLastOrg[3]; // 0x24
    float vPositionLastAng[3];
    float sprintFrac; // 0x3C: my name; 0 to 1 in 300 ms
    float fLastIdleFactor; // 0x40
    float vLastMoveOrg[3];
    float vLastMoveAng[3]; // 0x50
};
static_assert(sizeof(playerEntity_t) == 0x5C);

enum ShockViewTypes : int32_t // shellshock_parms_t::screenBlend.type
{
    SHELLSHOCK_VIEWTYPE_BLURRED = 0,
    SHELLSHOCK_VIEWTYPE_FLASHED = 1,
};

struct shellshock_t
{
    const shellshock_parms_t *parms;
    int32_t startTime;
    int32_t duration;
    int32_t loopEndTime;
    float sensitivity;
    float viewDelta[2];
    int32_t hasSavedScreen;
};

struct CgDepthOfField
{
    float viewModelStart;
    float viewModelEnd;
    float nearStart;
    float nearEnd;
    float farStart;
    float farEnd;
    float nearBlur;
    float farBlur;
};

// A flag is the low byte of its field. The names in the files: cg_visionsets.cpp.
struct visionSetVars_t
{
    bool glowEnabled;
    float glowBloomCutoff;
    float glowBloomDesaturation;
    float glowBloomIntensity0;
    float glowRadius0; // 0x10
    bool filmEnabled;
    float filmColorTemp;
    float filmHue;
    float filmSaturation; // 0x20
    float filmBrightness;
    float filmContrast;
    bool filmInvert;
    float filmBlackLevel[3]; // 0x30
    float filmWhiteLevel[3];
    float filmTintDLRange[4]; // 0x48
    float filmDarkTint[3];    // 0x58
    float filmMidTint[3];
    float filmLightTint[3];
    bool dofEnabled; // 0x7C: the DLL reads it and does not use it
    float dofNearBlur;
    float dofFarBlur;
    float dofNearStart;
    float dofNearEnd;
    float dofFarStart; // 0x90
    float dofFarEnd;
    bool reviveEnabled;
    float reviveContrastEdge;
    float reviveBrightnessEdge; // 0xA0
    float reviveDesaturationEdge;
    float reviveDarkTintEdge[3];
    float reviveLightTintEdge[3];
    float reviveBlurRadiusEdge; // 0xC0
    float reviveContrastCenter;
    float reviveBrightnessCenter;
    float reviveDesaturationCenter;
    float reviveDarkTintCenter[3];
    float reviveLightTintCenter[3];
    float reviveHighThreshold; // 0xE8
    float reviveLowThreshold;
    bool glow2Enabled; // 0xF0
    float glow2BloomCutoff;
    float glow2BloomDesaturation;
    float glow2BloomIntensity;
    float glow2Radius; // 0x100
    float rayExpansion;
    float rayIntensity;
    float rayFalloff;
    float godraysColorTint[3]; // 0x110
};
static_assert(sizeof(visionSetVars_t) == 0x11C);

enum visionSetMode_t : int32_t
{
    VISIONSETMODE_NAKED = 0,
    VISIONSETMODE_NIGHT = 1,
    VISIONSETMODE_FLAGGED = 2, // my name: while the player has the entity flag 0x2000000
    VISIONSETMODECOUNT = 3,
};
constexpr int32_t MAX_PRELOADED_VISIONSETS = 4;

enum visionSetLerpStyle_t : int32_t
{
    VISIONSETLERP_UNDEFINED = 0,
    VISIONSETLERP_NONE = 1,
    VISIONSETLERP_TO_LINEAR = 2,
    VISIONSETLERP_TO_SMOOTH = 3,
    VISIONSETLERP_BACKFORTH_LINEAR = 4,
    VISIONSETLERP_BACKFORTH_SMOOTH = 5,
};

struct visionSetLerpData_t
{
    int32_t timeStart;
    int32_t timeDuration;
    visionSetLerpStyle_t style;
};

struct GfxViewLight // 68 bytes: GfxLight
{
    uint8_t type;
    uint8_t canUseShadowMap;
    uint8_t unused[2];
    float color[3];
    float dir[3];
    float origin[3];
    float radius;
    float cosHalfFovOuter;
    float cosHalfFovInner;
    int32_t exponent;
    uint32_t spotShadowIndex;
    GfxLightDef *def;
};

struct refdef_t
{
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    float tanHalfFovX; // 0x10
    float tanHalfFovY;
    float vieworg[3];  // 0x18
    float viewaxis[3][3]; // 0x24
    float viewOffset[3];  // 0x48: the place of the player's eyes in the snapshot, for the effects
    float viewModelOrigin[3]; // 0x54: my name; vieworg and viewaxis again, before the renderer changes them
    float viewModelAxis[3][3];
    int32_t time;      // 0x84
    float zNear;       // 0x88: 0 for the default
    float blurRadius;  // 0x8C
    CgDepthOfField dof; // 0x90
    // From here on the vision set, as the renderer takes it. The names of the parts are from the vision files.
    bool filmEnabled; // 0xB0
    float filmColorTemp;
    float filmHue;
    float filmSaturation;
    float filmContrast; // 0xC0
    float filmBrightness;
    bool filmInvert;
    float filmBlackLevel[3];
    float filmWhiteLevel[3]; // 0xD8
    float filmDarkTint[3];   // 0xE4
    float filmMidTint[3];
    float filmLightTint[3];
    float filmTintDLRange[4]; // 0x108
    float unknown_118;        // 0x118: scaled by the night vision fade
    bool glowEnabled;         // 0x11C
    float glowBloomCutoff;
    float glowBloomDesaturation;
    float glowBloomIntensity0;
    float glowRadius0;
    int32_t unknown_130[9];
    bool glow2Enabled; // 0x154
    float glow2BloomCutoff;
    float glow2BloomDesaturation;
    float glow2BloomIntensity;
    float glow2Radius;
    float rayExpansion;
    float rayIntensity;
    float rayFalloff; // 0x170
    int32_t unknown_174[2];
    float godraysColorTint[3]; // 0x17C
    int32_t unknown_188;
    bool reviveEnabled; // 0x18C
    int32_t unknown_190[4];
    float reviveHighlightRange[2]; // 0x1A0: contrast and brightness of the center
    int32_t unknown_1A8[7];
    float reviveDarkTintCenter[3]; // 0x1C4
    int32_t unknown_1D0[3];
    float reviveLightTintCenter[3]; // 0x1DC
    int32_t unknown_1E8[4];
    float reviveDesaturationCenter; // 0x1F8
    int32_t unknown_1FC[4];
    float reviveContrastEdge; // 0x20C
    float reviveBrightnessEdge;
    int32_t unknown_214[7];
    float reviveDarkTintEdge[3]; // 0x230
    int32_t unknown_23C[3];
    float reviveLightTintEdge[3]; // 0x248
    int32_t unknown_254[4];
    float reviveDesaturationEdge; // 0x264
    float reviveBlurRadiusEdge;
    int32_t unknown_26C[3];
    float reviveHighThreshold; // 0x278
    float reviveLowThreshold;
    int32_t unknown_280[5];
    GfxViewLight primaryLights[255]; // 0x294
    int32_t localClientNum; // 0x4650
};
static_assert(offsetof(refdef_t, dof) == 0x90);
static_assert(offsetof(refdef_t, filmTintDLRange) == 0x108);
static_assert(offsetof(refdef_t, reviveLowThreshold) == 0x27C);
static_assert(offsetof(refdef_t, primaryLights) == 0x294 + 4);

// ---- the hud ----

struct score_t
{
    int32_t client;
    int32_t score;
    int32_t ping;
    int32_t deaths;
    team_t team;
    int32_t kills;
    int32_t rank;
    int32_t assists;
    Material *hStatusIcon;
    Material *hRankIcon;
};

// CG_MenuShowNotify, 0x1028AD00
enum hudMenuNotify_t : int32_t
{
    MENU_SHOW_HEALTH = 0,
    MENU_SHOW_AMMO = 1,
    MENU_SHOW_COMPASS = 2,
    MENU_SHOW_STANCE = 3,
    MENU_SHOW_OFFHAND = 4,
    MENU_SHOW_SCOREBOARD = 5,
    MENU_SHOW_SPRINT = 6,
};

enum InvalidCmdHintType : int32_t
{
    INVALID_CMD_NONE = 0,
};

// ---- the frame ----

enum DemoType : int32_t
{
    DEMO_TYPE_NONE = 0,
    DEMO_TYPE_CLIENT = 1,
    DEMO_TYPE_SERVER = 2,
};

enum CubemapShot : int32_t
{
    CUBEMAPSHOT_NONE = 0,
    CUBEMAPSHOT_RIGHT = 1,
    CUBEMAPSHOT_LEFT = 2,
    CUBEMAPSHOT_BACK = 3,
    CUBEMAPSHOT_FRONT = 4,
    CUBEMAPSHOT_UP = 5,
    CUBEMAPSHOT_DOWN = 6,
};

// The camera of cover on its way from one place to another (cg_covercamera.cpp). Times are in seconds. My names.
struct coverCamera_t
{
    float startTime;
    float rampUp;
    float rampDown;
    float total;
    float from[3]; // 0x10
    float fromYaw;
    float delay; // 0x20
    uint32_t mode; // written only
    int32_t isTracking; // turns the view so that it stays on the target
    float target[3]; // 0x2C
    float lastViewAngles[3];
    float playerTurn[3]; // 0x44: what the player turned the view by since the start
    int32_t hasTargetYaw; // 0x50: goes to targetYaw instead of the target
    float targetYaw;
    float dashFromPitch;
    int32_t isExiting; // 0x5C
};
static_assert(sizeof(coverCamera_t) == 0x60);

// A camera made by a script or by cover and traversal, with the state of its blend. The layout of the custom cameras
// is in cg_customcamera.cpp.
struct customCameraView_t // my name
{
    float origin[3];
    float angles[3];
    float fov;
    CgDepthOfField dof;
};

struct cg_t
{
    int32_t clientNum;
    int32_t localClientNum;
    DemoType demoType;
    CubemapShot cubemapShot;
    int32_t cubemapSize; // 0x10
    int32_t renderScreen;
    int32_t latestSnapshotNum;
    int32_t latestSnapshotTime;
    snapshot_t *snap; // 0x20
    snapshot_t *nextSnap;
    snapshot_t activeSnapshots[2];
    float frameInterpolation; // 0x4E510
    int32_t frametime;
    int32_t time;
    int32_t oldTime;
    int32_t physicsTime;
    int32_t mapRestart;
    int32_t renderingThirdPerson; // 0x4E528
    int32_t viewMoved;     // 0x4E52C: my name; the drawn eye is 6 or more units away from predictedEye
    float predictedEye[3]; // 0x4E530: my name
    playerState_t predictedPlayerState; // 0x4E53C
    centity_t predictedPlayerEntity;    // 0x51760
    playerEntity_t playerEntity;        // 0x51990
    int32_t predictedErrorTime;         // 0x519EC
    float predictedError[3];
    float landChange; // 0x519FC
    int32_t landTime;
    int32_t unknown_51A04;
    int32_t unknown_51A08;
    float heightToCeiling; // 0x51A0C
    refdef_t refdef;       // 0x51A10
    float refdefViewAngles[3]; // 0x56094
    int32_t unknown_560A0[84];
    float swayViewAngles[3]; // 0x561F0
    float swayAngles[3];
    float swayOffset[3];
    int32_t iEntityLastType[MAX_GENTITIES]; // 0x56214
    XModel *pEntityLastXModel[MAX_GENTITIES];
    float zoomSensitivity; // 0x58214
    bool isLoading;
    char objectiveText[1024];
    char scriptMainMenu[256]; // 0x58619
    int32_t scoresRequestTime; // 0x5871C
    int32_t numScores;
    int32_t teamScores[4]; // 0x58724
    int32_t teamPings[4];
    int32_t teamPlayers[4];
    score_t scores[MAX_CLIENTS]; // 0x58754
    int32_t scoreLimit;          // 0x58934
    int32_t unknown_58938;
    int32_t showScores;
    int32_t scoreFadeTime; // 0x58940
    int32_t scoresTop;
    int32_t scoresOffBottom;
    int32_t scoresBottom;
    int32_t scoresSelected[8]; // 0x58950: the selected line and what the mouse is over
    int32_t drawHud;           // 0x58970
    int32_t crosshairClientNum;
    int32_t crosshairClientLastTime;
    int32_t crosshairClientStartTime;
    int32_t identifyClientNum; // 0x58980
    int32_t cursorHintIcon;
    int32_t cursorHintTime;
    int32_t cursorHintFade;
    int32_t cursorHintString; // 0x58990
    int32_t coverHint;
    int32_t lastClipFlashTime; // 0x58998
    int32_t unknown_5899C;
    int32_t lastHealthPulseReset; // 0x589A0: my name; 1 after a restart
    int32_t lastHealthClient;     // 0x589A4
    float lastHealth;
    float healthOverlayFromAlpha;
    float healthOverlayToAlpha; // 0x589B0
    int32_t healthOverlayPulseTime;
    int32_t healthOverlayPulseDuration;
    int32_t healthOverlayPulsePhase;
    bool healthOverlayHurt; // 0x589C0
    int32_t healthOverlayLastHitTime;
    float healthOverlayOldHealth;
    int32_t healthOverlayPulseIndex;
    int32_t proneBlockedEndTime; // 0x589D0
    int32_t lastStance;
    int32_t lastStanceChangeTime;
    int32_t lastStanceFlashTime;
    int32_t voiceTime; // 0x589E0
    uint32_t weaponSelect;
    int32_t weaponSelectTime;
    uint32_t weaponLatestPrimaryIdx;
    int32_t prevViewmodelWeapon; // 0x589F0
    int32_t phoneModeState;      // 0x589F4: my name
    int32_t unknown_589F8;
    bool weaponWasSelected[MAX_WEAPONS]; // 0x589FC: my name
    int32_t weaponBeforePhone; // 0x58AFC: my name; the last weapon that is not the phone
    int32_t phoneActionSlot;   // 0x58B00: my name
    int32_t unknown_58B04;
    int32_t equippedOffHand; // 0x58B08
    viewDamage_t viewDamage[8];
    int32_t damageTime; // 0x58B6C
    int32_t lastPainSoundTime; // 0x58B70: my name
    int32_t unknown_58B74[4];
    int32_t weaponIdleTime; // 0x58B84
    int32_t nomarks; // 0x58B88
    int32_t v_dmg_time;
    float v_dmg_pitch; // 0x58B90
    float v_dmg_roll;
    float fBobCycle;
    float xyspeed;
    float traverseCameraDist; // 0x58BA0: my name
    float kickAVel[3];
    float kickAngles[3]; // 0x58BB0
    float offsetAngles[3];
    float gunPitch; // 0x58BC8
    float gunYaw;
    float gunXOfs;
    float gunYOfs;
    float gunZOfs;
    float vGunOffset[3]; // 0x58BDC
    float vGunSpeed[3];
    bool unknown_58BF4; // 0x58BF4: set by the client's input
    int32_t unknown_58BF8[3];
    float viewModelAxis[4][3]; // 0x58C04
    uint8_t sprintBlink;         // 0x58C34: my name
    int32_t sprintFullSoundTime; // 0x58C38: my name
    int32_t unknown_58C3C;
    float rumbleScale; // 0x58C40
    float compassNorthYaw;
    float compassNorth[2];
    Material *compassMapMaterial; // 0x58C50
    float compassMapUpperLeft[2];
    float compassMapWorldSize[2];
    int32_t compassFadeTime; // 0x58C64
    int32_t healthFadeTime;
    int32_t ammoFadeTime;
    int32_t stanceFadeTime; // 0x58C70
    int32_t sprintFadeTime;
    int32_t offhandFadeTime;
    int32_t offhandFlashTime;
    shellshock_t shellshock; // 0x58C80
    struct
    {
        int32_t time;
        int32_t duration;
    } testShock; // 0x58CA0
    int32_t holdBreathTime; // 0x58CA8
    int32_t holdBreathInTime;
    int32_t holdBreathDelay; // 0x58CB0
    float holdBreathFrac;
    float radarProgress;         // 0x58CB8: my name; how far the radar's line is, 0 to 1
    const FxEffectDef *pendingFireEffect; // 0x58CBC: my name; of a cooked grenade, played after the view is known
    uint32_t pendingBrassEvents; // 0x58CC0: my name; the same for EV_EJECT_BRASS
    float selectedLocation[2];   // 0x58CC4
    SprintState sprintStates;
    int32_t adsViewErrorDone; // 0x58CE4
    int32_t inKillCam;        // 0x58CE8
    int32_t unknown_58CEC;
    bgs_t bgs; // 0x58CF0, to 0x870AC
    cpose_t viewModelPose; // 0x870B0
    visionSetVars_t visionSetPreLoaded[MAX_PRELOADED_VISIONSETS]; // 0x8710C: the last files that were read
    char visionSetPreLoadedName[MAX_PRELOADED_VISIONSETS][64];
    visionSetVars_t visionSetFrom[VISIONSETMODECOUNT];    // 0x8767C
    visionSetVars_t visionSetTo[VISIONSETMODECOUNT];      // 0x879D0
    visionSetVars_t visionSetCurrent[VISIONSETMODECOUNT]; // 0x87D24
    visionSetLerpData_t visionSetLerpData[VISIONSETMODECOUNT]; // 0x88078
    visionSetVars_t visionSetSecondary;         // 0x8809C
    visionSetLerpData_t visionSetSecondaryLerp; // 0x881B8
    char visionName[VISIONSETMODECOUNT][64];    // 0x881C4
    char visionNameSecondary[64];               // 0x88284
    int32_t visionSetMode;                      // 0x882C4: my name; visionSetMode_t
    int32_t visionSetPrevMode;                  // 0x882C8: my name
    float visionSetSecondaryFrac; // 0x882CC
    bool weaponDofActive;         // 0x882D0: my name
    float weaponDofBlur;
    float weaponDofStart;
    float weaponDofEnd;
    int32_t unknown_882E0[2];
    int32_t extraButtons; // 0x882E8
    int32_t lastActionSlotTime;
    int32_t unknown_882F0[20];
    bool playerTeleported; // 0x88340
    int32_t inputBlockedStart; // 0x88344: my name; when the server command came
    int32_t inputBlockedUntil; // 0x88348: my name; the client sends no buttons before this cg.time (0x102FBD80)
    int32_t cameraEntity[2]; // 0x8834C: my name; server command R
    int32_t weaponSelectionBlocked; // 0x88354: my name; CLGame::blockWeaponSelection sets it (0x102FCFF0)
    coverCamera_t coverCamera; // 0x88358
    int32_t coverExitFrames;  // 0x883B8: my name; how long the view still glides after cover
    uint32_t lastCoverFlags;  // 0x883BC: my name
    uint32_t lastDucked;      // 0x883C0: my name; pm_flags & PMF_DUCKED
    int32_t unknown_883C4[18];
    customCameraView_t playerCamera; // 0x8840C: my name; the view without a custom camera
    int32_t customCamera[200];
    float fov;                // 0x8877C: my name; in degrees
    float adsFovFrac;         // 0x88780: my name
    int32_t predictedStepTime; // 0x88784: my name
    float predictedStep;       // 0x88788: my name; units the view still has to go up or down
    struct
    {
        float aimSpreadScale;
    } lastFrame; // 0x8878C
    int32_t vehicleFrame; // 0x88790
};

struct cgMedia_t // from 0x113FAC80
{
    Material *whiteMaterial;
    Material *teamStatusBar; // hudcolorbar
    Material *balloonMaterial;
    Material *connectionMaterial;
    Material *youInKillCamMaterial; // 0x10
    Material *rivalMaterial;
    Material *tracerMaterial;
    Material *laserMaterial;
    Material *laserLightMaterial; // 0x20
    Material *lagometerMaterial;
    Material *reticleCenterDot;
    Material *reticleCenterDash;
    Material *reticleCenterFriendly; // 0x30
    Material *reticleCircle;
    Material *reticleBlindFire;
    Material *spreadDebugCircle;
    XModel *nightVisionGoggles; // 0x113FFE54 in the DLL; nothing that sets it was found
    Material *hintMaterials[280]; // 0x44: by hint number; from 24 on the weapons
    Material *stanceMaterials[8]; // 0x4A0
    Material *objectiveMaterials[3]; // 0x4C0
    Material *friendMaterials[2];
    Material *damageMaterial[5]; // 0x4D4
    Material *mantleHint; // 0x4E8
    Material *climbHint;
    Material *darknessIcon; // 0x4F0
    Font_s *smallDevFont;
    Font_s *bigDevFont;
    // The sounds from 0x113FB17C to 0x113FFDF4 are in cgSounds_t.
    Material *compassping_enemy_y; // 0x5174
    Material *compassping_friendlyyelling;
    Material *compassping_enemy;
    Material *compassping_enemyfiring; // 0x5180
    Material *compassping_enemyyelling;
    Material *compassping_rival;
    Material *compassping_grenade;
    Material *compassping_explosion; // 0x5190
    Material *mp_bond_map;
    Material *compassping_awareness;
    Material *compass_radarline;
    Material *compass_helicopter_friendly; // 0x51A0
    Material *compass_helicopter_enemy;
    Material *compass_plane_friendly;
    Material *compass_plane_enemy;
    Material *grenadeIconFrag; // 0x51B0
    Material *grenadeIconFlash;
    Material *grenadeIconThrowBack;
    Material *grenadePointer;
    Material *proxIcon; // 0x51C0
    Material *proxReclaim;
    FxImpactTable *fx; // 0x51C8
    const FxEffectDef *fxNoBloodFleshHit;
    const FxEffectDef *fxVehicleTireDust; // 0x51D0
    int32_t unknown_51D4[2];
    Material *ammoCounterBullet; // 0x51DC
    Material *ammoCounterBeltBullet;
    Material *ammoCounterRifleBullet;
    Material *ammoCounterRocket;
    Material *ammoCounterShotgunShell;
    const FxEffectDef *customEffects[MAX_CUSTOM_EFFECTS]; // 0x51F0: CS_CUSTOM_IMPACTS
    int32_t customEffectTimes[MAX_CUSTOM_EFFECTS];
};

constexpr int32_t HINT_FIRST_WEAPON = 22; // cgMedia_t::hintMaterials[22 + weapon]
constexpr int32_t CG_SURFACE_SOUNDS = 30; // one for each surface type
struct cgSounds_t // from 0x113FB17C
{
    using List = const snd_alias_list_t *;
    List landDmgSound;
    List grenadeExplodeSound[CG_SURFACE_SOUNDS]; // 0x113FB180
    List rocketExplodeSound[CG_SURFACE_SOUNDS];
    List bulletHitSmallSound[CG_SURFACE_SOUNDS]; // 0x113FB270
    List bulletHitLargeSound[CG_SURFACE_SOUNDS];
    List bulletHitAPSound[CG_SURFACE_SOUNDS]; // 0x113FB360
    List shotgunHitSound[CG_SURFACE_SOUNDS];
    List bulletExitSmallSound[CG_SURFACE_SOUNDS]; // 0x113FB450
    List bulletExitLargeSound[CG_SURFACE_SOUNDS];
    List bulletExitAPSound[CG_SURFACE_SOUNDS]; // 0x113FB540
    List shotgunExitSound[CG_SURFACE_SOUNDS];
    // From here on twice as many: the second half is empty in the DLL.
    List stepSprintSound[2 * CG_SURFACE_SOUNDS]; // 0x113FB630
    List stepSprintSoundPlayer[2 * CG_SURFACE_SOUNDS];
    List stepRunSound[2 * CG_SURFACE_SOUNDS]; // 0x113FB810
    List stepRunSoundPlayer[2 * CG_SURFACE_SOUNDS];
    List stepWalkSound[2 * CG_SURFACE_SOUNDS]; // 0x113FB9F0
    List stepWalkSoundPlayer[2 * CG_SURFACE_SOUNDS];
    List stepProneSound[2 * CG_SURFACE_SOUNDS]; // 0x113FBBD0
    List stepProneSoundPlayer[2 * CG_SURFACE_SOUNDS];
    List stepLadderSound[2 * CG_SURFACE_SOUNDS]; // 0x113FBDB0
    List stepLadderSoundPlayer[2 * CG_SURFACE_SOUNDS];
    List landSound[CG_SURFACE_SOUNDS]; // 0x113FBF90, see EV_LANDING_DEFAULT
    List landSoundPlayer[CG_SURFACE_SOUNDS];
    List sprintingEquipmentSound; // 0x113FC188
    List sprintingEquipmentSoundPlayer;
    List runningEquipmentSound;
    List runningEquipmentSoundPlayer;
    List walkingEquipmentSound;
    List walkingEquipmentSoundPlayer;
    List foliageMovement; // 0x113FC1A0
    List bulletWhizby;
    List meleeSwingLarge;
    List meleeSwingSmall;
    List meleeHit; // 0x113FC1B0
    List meleeHitOther;
    List nightVisionOn;
    List nightVisionOff;
    List playerSprintGasp; // 0x113FC1C0
    List playerPain;
    List playerHeartBeatSound;
    List playerBreathInSound;
    List playerBreathOutSound; // 0x113FC1D0
    List playerBreathGaspSound;
    List playerSwapOffhand;
    List dashBlink;
    List scopeZoomIn; // 0x113FC1E0
    List scopeZoomOut;
    List tryUseDoorBashable; // 0x113FFDE8
    List hitDoorBashable;
    List smashDoorBashable;
};

struct cgs_t
{
    int32_t viewX;
    int32_t viewY;
    int32_t viewWidth;
    int32_t viewHeight;
    float viewAspect; // 0x10
    int32_t serverCommandSequence;
    int32_t processedSnapshotNum;
    int32_t localServer;
    char gametype[32]; // 0x20
    char szHostName[256];
    int32_t maxclients; // 0x140
    int32_t privateClients;
    char mapname[64];
    int32_t gameEndTime; // 0x188
    int32_t voteTime;
    int32_t voteYes; // 0x190
    int32_t voteNo;
    char voteString[256];
    int32_t unknown_298; // CS_REDCROSSHAIRS as a number
    XModel *gameModels[MAX_GAME_MODELS]; // 0x29C
    const FxEffectDef *fxs[MAX_GAME_EFFECTS]; // 0x69C
    const FxEffectDef *smokeGrenadeFx; // 0x87C
    shellshock_parms_t holdBreathParams; // 0x880
    char teamChatMsgs[TEAM_CHAT_LINES][271];    // 0xBE8
    int32_t teamChatMsgTimes[TEAM_CHAT_LINES];  // 0x1460
    int32_t teamChatPos; // 0x1480
    int32_t teamLastChatPos;
    float compassWidth;
    float compassHeight;
    float compassY; // 0x1490
    clientInfo_t corpseinfo[MAX_BODY_ENTITIES];
};

// A weapon in the client game. 0x38 bytes.
struct weaponInfo_t
{
    DObj_s *viewModelDObj;
    XModel *handModel;
    XModel *gogglesModel;
    XModel *rocketModel;
    XModel *knifeModel; // 0x10
    int32_t unknown_14[2];
    int32_t iPrevAnim; // 0x1C
    XAnimTree_s *tree; // 0x20
    int32_t registered;
    const char *translatedDisplayName; // 0x2C
    const char *translatedModename;
    const char *translatedAIOverlayDescription;
};

// The shared game code works on the state of the client game while one of these lives.
struct CgBgsScope
{
    CgBgsScope();
    ~CgBgsScope();
};

extern cg_t cg;
extern cgs_t cgs;
extern cgMedia_t cgMedia;
extern cgSounds_t cgSounds;
extern centity_t cg_entities[MAX_GENTITIES];
const float *CG_GetPlayerVelocity(int32_t clientNum); // as it is drawn
extern weaponInfo_t cg_weaponsArray[MAX_WEAPONS];

// ---- small helpers ----

inline centity_t *CG_GetEntity(int32_t entnum)
{
    return &cg_entities[entnum];
}
inline bool CG_IsPlayerFollowed() // the snapshot is that of a player, not of a free spectator
{
    return cg.nextSnap && cg.nextSnap->ps.otherFlags & POF_PLAYER;
}
const char *CG_ConfigString(int32_t index);
int32_t CG_ConfigStringInt(int32_t index);
Material *CG_RegisterMaterial(const char *name); // the default material for ""
const char *CG_va(const char *format, ...);
void CG_Printf(int32_t channel, const char *format, ...);
void CG_PrintWarning(int32_t channel, const char *format, ...);
void CG_PrintError(int32_t channel, const char *format, ...);
[[noreturn]] void CG_Error(const char *format, ...);
DObj_s *CG_GetClientDObj(int32_t handle);
int32_t CG_GetViewmodelWeapon(const playerState_t *ps); // the weapon or the off-hand one
// A part of the DLL that is not moved over yet. Reports it once and goes on without it.
void CG_Unported(const char *name, uint32_t address);
int32_t CG_GetUnportedCount();
// The client info of an entity: a player's own, or that of a corpse.
clientInfo_t *CG_GetEntityClientInfo(const centity_t *cent);

// The sounds that the animation script names. The script code keeps a number, in the DLL a pointer.
struct CgAnimScriptSounds
{
    int32_t Add(const char *name);
    const snd_alias_list_t *Get(int32_t number) const;
    void Clear() { count = 0; }

    const snd_alias_list_t *lists[256];
    int32_t count;
};
extern CgAnimScriptSounds cg_animScriptSounds;

// cg_main.cpp
void CG_Init(int32_t localClientNum, int32_t serverMessageNum, int32_t serverCommandSequence, int32_t clientNum);
void CG_Shutdown(int32_t localClientNum);
void CG_RegisterGraphics(int32_t localClientNum);
void CG_RegisterSounds();
void CG_RegisterItems(int32_t localClientNum);
void CG_LoadingString(const char *text);
void CG_CreateAnimTrees();
void CG_FreeAnimTrees();
void CG_SafeDObjFree(int32_t entnum);
void CG_FreeWeapons(int32_t localClientNum);

// cg_snapshot.cpp
void CG_ProcessSnapshots(int32_t localClientNum);
void CG_SetNextSnap(int32_t localClientNum, snapshot_t *snap);
void CG_ShutdownEntity(int32_t localClientNum, centity_t *cent);
void CG_ResetEntity(int32_t localClientNum, centity_t *cent);
void CG_SetFrameInterpolation();
void CG_RestartSmokeGrenades();

// cg_servercmds.cpp
void CG_ExecuteNewServerCommands(int32_t localClientNum, int32_t latestSequence);
void CG_ConfigStringModified(int32_t localClientNum);
void CG_ParseServerInfo();
void CG_SetConfigValues();
void CG_SetDvarsFromConfigStrings();
void CG_ParseFog();
void CG_SetNorthYaw();
void CG_ParseVote();
void CG_MapRestart(int32_t localClientNum, bool savePersist);
void CG_MenuShowNotify(int32_t localClientNum, int32_t menuToShow);
void CG_RequestScores(int32_t localClientNum);
void CG_ParsePlayerInfos();
void CG_ClearEntityEffects();
void CG_AddToTeamChat(const char *text);

// cg_playerstate.cpp
void CG_DamageFeedback(int32_t localClientNum, int32_t yawByte, int32_t pitchByte, int32_t damage);
void CG_Respawn(int32_t localClientNum);
void CG_TransitionPlayerState(int32_t localClientNum, playerState_t *ps, playerState_t *ops);

// cg_event.cpp
enum impactEffectFlags_t : uint32_t
{
    IMPACTEFFECT_HEADSHOT = 1,
    IMPACTEFFECT_FATAL = 2,
    IMPACTEFFECT_EXIT = 4,
};
const char *CG_GetEventName(int32_t event);
void CG_ImpactEffectForWeapon(uint32_t weapon, int32_t surfType, uint32_t impactFlags, const FxEffectDef **outEffect,
    const snd_alias_list_t **outSound);
void CG_CheckEvents(int32_t localClientNum, centity_t *cent);
void CG_EntityEvent(int32_t localClientNum, centity_t *cent, int32_t event);
void CG_Obituary(int32_t localClientNum, const entityState_t *ent);

// cg_localents.cpp
void CG_Laser_Add(const centity_t *cent, DObj_s *obj, const cpose_t *pose);
void CG_InitLocalEntities();
void CG_SpawnTracer(const float *start, const float *end);
void CG_RandomRightAndUp(float (*axis)[3]);
void CG_AddLocalEntityTracerBeams();

// cg_predict.cpp
void CG_PredictPlayerState(int32_t localClientNum);
void CG_InterpolatePlayerState(int32_t localClientNum, bool grabAngles);

// cg_ents.cpp
void CG_CalcEntityLerpPositions(int32_t localClientNum, centity_t *cent);
bool CG_AddPacketEntities(int32_t localClientNum); // true: the turret that the player uses is among them
void CG_UpdateCullOrigin(int32_t localClientNum, int32_t entnum, const float *origin);
void CG_ProcessEntity(int32_t localClientNum, centity_t *cent);

// cg_water_fx.cpp
void CG_InitWaterEffects();
void CG_FindWaterAroundPlayer(const centity_t *cent);
void CG_WaterFxEvent(const centity_t *cent, int32_t event);
void CG_UpdateWaterEffects(); // after all entities

void CG_AdjustPositionForMover(int32_t localClientNum, const float *in, int32_t moverNum, int32_t fromTime,
    int32_t toTime, float *out, float *outDeltaAngles);
bool CG_DObjGetWorldTagPos(const cpose_t *pose, DObj_s *obj, uint32_t tagName, float *pos);
bool CG_DObjGetWorldBoneMatrix(const cpose_t *pose, DObj_s *obj, uint8_t boneIndex, float (*axis)[3], float *origin);
bool CG_DObjGetWorldTagMatrix(const cpose_t *pose, DObj_s *obj, uint32_t tagName, float (*tagMat)[3], float *origin);

// The place of the sound of an entity: where it is in the next snapshot.
void CG_PlayEntitySoundAlias(int32_t entnum, const snd_alias_list_t *list);
void CG_PlayEntitySoundAliasByName(int32_t entnum, const char *name); // null and "" play nothing
// Null for a sound that the stock files do not have.
const snd_alias_list_t *CG_FindSound(const char *name);
void CG_PlayBoltedEffect(const FxEffectDef *def, int32_t entnum, uint32_t tagName);
void CG_PlayBoltedEffectOnModel(const FxEffectDef *def, int32_t entnum, const XModel *model, uint32_t tagName);
DObj_s *CG_PreProcess_GetDObj(int32_t localClientNum, int32_t entnum, int32_t eType, XModel *model, bool forceUpdate);
void CG_mg42_PreControllers(DObj_s *obj, centity_t *cent);
void CG_UpdateBModelWorldBounds(int32_t localClientNum, centity_t *cent, bool force);
// cg_world.cpp: what traces can hit
void CG_ClearEntityWorld();
void CG_LinkEntity(const centity_t *cent, bool moved);
void CG_UnlinkEntity(int32_t entnum);
void CG_ForgetCullOrigin(int32_t entnum); // the next frame looks up the lights of the entity again
void CG_DObjCalcPose(const cpose_t *pose, DObj_s *obj, const uint32_t *partBits);
const DObjAnimMat *CG_DObjCalcBone(const cpose_t *pose, DObj_s *obj, uint8_t boneIndex);
void CG_UpdateEntInfo(int32_t localClientNum);
void CG_ProcessClientNoteTracks(int32_t entnum);

// cg_consolecmds.cpp
void CG_InitConsoleCommands();

// cg_scoreboard.cpp
void CG_ScrollScoreboardDown();
void CG_ScrollScoreboardUp();
bool CG_ScoreboardKey(int32_t key, bool down);
void CG_DrawScoreboard();
void CG_ScoresDown(int32_t localClientNum);
void CG_ToggleScores_f();

// cg_draw_names.cpp
void CG_DrawPlayerNames();
void CG_DrawFlashDamage();
void CG_DrawDamageDirectionIndicators();
bool CG_DrawFollow();
void CG_DrawSpectatorControls();
void CG_DrawVote();

// cg_draw_reticles.cpp
void CG_CalcCrosshairPosition(float *x, float *y);
bool CG_LooksLikeDefault(const Material *material); // by the name of its first texture: true for nearly all

// cg_compass.cpp
enum CompassType : int32_t
{
    COMPASS_TYPE_PARTIAL = 0, // the minimap
    COMPASS_TYPE_FULL = 1,    // the map of the phone. The DLL has a third type that nothing uses
};
void CG_ClearCompassPingData();
void CG_ParseMinimap();
void CG_CompassUpdateRadar();
void CG_CompassAddWeaponPingInfo(const centity_t *cent, const float *origin, int32_t msec);
void CG_CompassUpdateVehicleInfo(int32_t entnum);
void CG_CompassDrawPlayerBack(CompassType type, const rectDef_s &parent, const rectDef_s &rect, Material *material,
    float *color);
void CG_CompassDrawPlayerMap(CompassType type, const rectDef_s &parent, const rectDef_s &rect, float *color);
void CG_CompassDrawPlayerMapBorder(const rectDef_s &parent, const rectDef_s &rect, Material *material, float *color);
void CG_CompassDrawPlayerMapLocationSelector(const rectDef_s &parent, const rectDef_s &rect, const float *color);
void CG_CompassDrawPlayer(CompassType type, const rectDef_s &parent, const rectDef_s &rect, Material *material, float *color);
void CG_CompassDrawFriendlies(CompassType type, const rectDef_s &parent, const rectDef_s &rect, float *color);
void CG_CompassDrawVehicles(int32_t eType, const rectDef_s &parent, const rectDef_s &rect, const float *color);
void CG_CompassDrawPlayerPointers(CompassType type, const rectDef_s &parent, const rectDef_s &rect, Material *material,
    const float *color);

// cg_players.cpp
void CG_ResetPlayerEntity(int32_t localClientNum, centity_t *cent);
// Bits that CG adds to the render flags of a player's DObj. In the DLL they are DObj_s + 0x80: 3 and 12.
void CG_Player_PreControllers(DObj_s *obj, centity_t *cent);
void CG_UpdatePlayerDObj(int32_t localClientNum, centity_t *cent, clientInfo_t *ci);
void CG_CopyCorpseInfo(clientInfo_t *corpse, const clientInfo_t *player);
void CG_Player(int32_t localClientNum, centity_t *cent);
void CG_Corpse(int32_t localClientNum, centity_t *cent);
void CG_UpdatePlayerAnimation(int32_t localClientNum, centity_t *cent);
void CG_AddAllPlayerSpriteDrawSurfs(int32_t localClientNum);
void CG_SetPlayerFade(DObj_s *obj, int32_t entnum);

// cg_lagometer.cpp
void CG_AddLagometerFrameInfo();
void CG_AddLagometerSnapshotInfo(const snapshot_t *snap); // null: a snapshot was lost
void CG_DrawLagometer();

// cg_hudelem.cpp
void CG_Draw2dHudElems(int32_t localClientNum, bool foreground);
void CG_AddHudElemWaypoints();
void CG_TranslateHudElemMessage(int32_t localClientNum, const char *message, const char *messageType, char *buffer,
    int32_t size);

// cg_view.cpp
bool CG_DrawActiveFrame(int32_t localClientNum, int32_t serverTime, DemoType demoType, CubemapShot cubemapShot,
    int32_t cubemapSize, int32_t renderScreen);
void CG_InitView(int32_t localClientNum);
void CG_CalcViewValues(int32_t localClientNum);
void CG_SetupSnapshotView(); // the eyes of the player in the snapshots: the origin of all effects and poses
float CG_GetViewFov(bool forCustomCamera);
// How far the sight has zoomed in, 0 to 1. False: not at all. jb_mp_s: 0x1027D6D0
bool CG_GetWeaponZoomFrac(float *zoomFrac);
bool CG_IsScoped(); // through his own weapon or that of a turret

// cg_visionsets.cpp
void CG_InitVisionSets();
void CG_VisionSetConfigString_Naked();
void CG_VisionSetConfigString_Night();
void CG_VisionSetConfigString_Flagged();
void CG_VisionSetConfigString_Secondary();
void CG_VisionSetsUpdate();
void CG_VisionSetApplyToRefdef();
bool CG_LookingThroughNightVision();

// cg_shellshock.cpp
void CG_UpdateShellShock(const shellshock_parms_t *parms, int32_t start, int32_t duration);
void CG_StartShakeCamera(float scale, int32_t duration, const float *source, float radius);
void CG_ShakeCamera();
void CG_ClearCameraShakes();
void CG_DrawShellShockBlend();
void CG_Blur(int32_t time, float endBlur, int32_t timeType, int32_t priority);
void CG_ClearBlur();
float CG_GetBlur();
void CG_UpdateBlur();

// cg_customcamera.cpp
void CG_InitCustomCameras();
void CG_CustomCameraServerCommand(int32_t localClientNum);
bool CG_CustomCameraActive();
void CG_CustomCameraCalcView(const playerState_t *ps, float *origin, float *angles);
float CG_CustomCameraCalcFov(float fov);
void CG_CustomCameraCalcDof();
void CG_UpdateCoverCamera(int32_t localClientNum);
void CG_ApplyShellShockKick(); // turns the view by the noise of the shock
bool CG_LoadShellShock(const char *name, shellshock_parms_t *parms);
bool CG_IsFlashbanged();
void CG_DrawCrosshair();
extern shellshock_parms_t cg_shellshockParms[CG_MAX_SHOCKS + 1]; // 0: the test shock of the console

// cg_weapons.cpp
void CG_SetupWeaponDef();
void CG_RegisterWeapon(int32_t localClientNum, int32_t weapon);
void CG_SelectWeaponIndex(int32_t localClientNum, uint32_t weapon);
bool CG_PlayerHasWeapon(uint32_t weapon);
bool CG_WeaponHasAmmo(const WeaponDef *weapDef);
// type: a weapInventoryType_t, or WEAPINVENTORYCOUNT for any
void CG_NextWeapon_f(); // the command weapnext
// The weapon carousel, +weaponmenu (cg_draw_weaponcarousel.cpp)
void CG_GroupInventoryItems();
void CG_WeaponMenu_Select();
void CG_WeaponMenuCycle_Down();
void CG_WeaponMenuCycle_Up();
void CG_WeaponMenuCycle_Option();
void CG_WeaponMenu_f();
void CG_CheckWeaponCarouselHold(int32_t *openedTime); // the time of the press, 0 when it is done
bool CG_CycleWeapPrimary(int32_t localClientNum, bool cycleForward, bool skipEmpties, int32_t type);
void CG_SetEquippedOffHand(int32_t localClientNum, int32_t weapon);
void CG_SelectAvailableOffHand(int32_t localClientNum);
void CG_UpdateHandViewmodels(int32_t localClientNum, XModel *newHands);
void CG_UpdateViewWeaponAnim(int32_t localClientNum);
void CG_FireWeapon(int32_t localClientNum, centity_t *cent, int32_t event, uint32_t tagName, uint32_t weapon,
    const playerState_t *ps);
void CG_AddViewWeapon(int32_t localClientNum);
void CG_AddPlayerWeapon(int32_t localClientNum, const playerState_t *ps, centity_t *cent, bool draw);
void CG_AbortPhoneMode(int32_t localClientNum);
void CG_OutOfAmmoChange(int32_t localClientNum);
bool CG_CycleWeapOffhand(int32_t localClientNum, bool forward, bool withAmmoOnly);
void CG_UseOffHand(int32_t localClientNum, const centity_t *cent, uint32_t weapon);
void CG_EjectWeaponBrass(int32_t localClientNum, const entityState_t *ent, int32_t event, uint32_t shells);
uint32_t CG_GetFlashTag(const centity_t *cent); // a script string
bool CalcMuzzlePoint(int32_t entnum, float *muzzle, uint32_t flashTag);
void CG_BulletHitEvent(int32_t localClientNum, int32_t sourceEntityNum, int32_t targetEntityNum, uint32_t weapon,
    const float *startPos, const float *position, const float *normal, int32_t surfType, uint32_t impactFlags);
void CG_BulletHitClientEvent(int32_t localClientNum, int32_t sourceEntityNum, const float *startPos,
    const float *position, int32_t surfType, int32_t event);
int32_t CG_GetWeaponCount(); // BG_GetNumWeapons, with weapon 0
bool CG_PlayerUsingScopedTurret();
// The models that hang on a weapon's own: attachments and the rounds in the cylinder.
int32_t CG_AddWeaponAttachments(DObjModel_s *models, int32_t count, const WeaponDef *weapDef);
bool CG_IsBulletShown(const WeaponDef *weapDef, int32_t index, const playerState_t *ps);
void CG_UpdateHoldBreath(int32_t localClientNum);
void CG_UpdateViewModelPose(DObj_s *obj);

// cg_draw.cpp
void CG_Draw2D(int32_t localClientNum);
void CG_UpdateTestFx(); // fxTest with a time
bool CG_ShouldDrawHud(); // not behind the menus, unless cl_hudDrawsBehindUI
bool CG_IsReserveLow(int32_t weapon);
bool CG_IsClipLow(int32_t weapon);
float CG_FadeHudMenu(const CgDvar &dvar, int32_t startTime);
void CG_OwnerDraw(int32_t localClientNum, const rectDef_s &rect, const rectDef_s &parentRect, int32_t ownerDraw, float textScale, Font_s *font,
    const float *color, Material *material, int32_t textStyle);
void CG_PriorityCenterPrint(int32_t localClientNum, const char *text, int32_t priority);
void CG_ClearCenterPrint();
void CG_BoldGameMessage(int32_t localClientNum, const char *text, int32_t lifetime);
void CG_GameMessage(int32_t localClientNum, const char *text, int32_t lifetime);
void CG_DrawCenterPrint();
void CG_DrawTeamChat();

} // namespace qos
