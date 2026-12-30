// suqos_viewcheck: what a player sees of himself, without a window, a server or the program.
//   suqos_viewcheck <game folder> [-msec <frame>] [-only <part>] [-record <file>] [-pictures <folder> <every>] [-trace]
//       [-bolt <0, 1 or 2>]
// A server player and the real client game (CG_DrawActiveFrame) play the same script: he walks, sprints, aims, changes
// weapons, reloads, crouches and jumps. For each frame it keeps the camera, the animations and the bones, and it says
// where the hands or the weapon jump on the screen. -bolt asks for tag_flash when the effects are updated: 1 as
// the program does, 2 for that bone alone, which was once a fault. -record writes everything for a comparison with the DLL.

#include "cg_connect.h"
#include "cg_dvars.h"
#include "cg_local.h"
#include "cg_math.h"

#include "bgame/bg_animtree.h"
#include "bgame/bg_bullet.h"
#include "bgame/bg_cover_local.h"
#include "bgame/bg_local.h"
#include "bgame/bg_playertypes.h"
#include "database/zone/load_model.h"
#include "database/zone/load_world.h"
#include "database/zone/zone_registry.h"
#include "database/zone/zone_stream.h"
#include "game/g_local.h"
#include "ik/ik.h"
#include "ik/ik_connect.h"
#include "qcommon/check_record.h"
#include "qcommon/cm_public.h"
#include "server/sv_public.h"
#include "xanim/anim_record.h"
#include "xanim/dobj.h"
#include "xanim/dobj_management.h"
#include "xanim/xanim.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

using namespace bg_math;

// ---- what the client game and the IK ask of the server, which is not there ----

gentity_t g_entities[MAX_GENTITIES];
bgs_t level_bgs;
bool SV_IsRunning() { return true; } // so that the IK asks here

// An endless floor, high above the map: he can run as far as the script wants.
constexpr float VC_FLOOR = 16384.0f;

static void TraceFloor(trace_t *results, const float *start, const float *mins, const float *, const float *end, int32_t,
    uint32_t)
{
    constexpr double CLIP_EPSILON = 0.125;
    std::memset((void *)results, 0, sizeof(*results));
    results->fraction = 1.0f;
    const double low = mins ? mins[2] : 0.0;
    const double from = start[2] + low - VC_FLOOR, to = end[2] + low - VC_FLOOR;
    results->startsolid = from < 0.0;
    results->allsolid = from < 0.0 && to < 0.0;
    if (from >= 0.0 && to < CLIP_EPSILON && to < from)
        results->fraction = (float)std::max((from - CLIP_EPSILON) / (from - to), 0.0);
    else if (results->allsolid)
        results->fraction = 0.0f;
    if (results->fraction == 1.0f)
        return;
    results->normal[2] = 1.0f;
    results->walkable = true;
    results->contents = 1;
    results->hitType = TRACE_HITTYPE_ENTITY;
    results->hitId = ENTITYNUM_WORLD;
}
void G_TraceCapsule(trace_t *results, const float *start, const float *mins, const float *maxs, const float *end,
    int32_t passEntityNum, uint32_t contentMask)
{
    TraceFloor(results, start, mins, maxs, end, passEntityNum, contentMask);
}
void GScr_LoadConsts() {}
void BG_RegisterEngineDvar(BGDvar *) {}
bool DB_UsesConsolation() { return false; }
int32_t SND_GetBusFromName(const char *) { return 0; }
const void *Phys_GetImpactAlias(int32_t, int32_t) { return nullptr; }
void DynEntCl_ClipMoveTrace(const moveclip_t *, trace_t *) {}
void DynEntCl_PointTrace(const pointtrace_t *, trace_t *) {}
void FX_LockEffect(FxEffect *) {}
void FX_UnlockEffect(FxEffect *) {}
void FX_ThroughWithEffect(FxEffect *) {}
bool CG_GetEntityPose(int32_t, float *, float *) { return false; }

// ---- the script of the player ----

constexpr int32_t VC_START_TIME = 100000;
constexpr int32_t VC_SERVER_MSEC = 50;
constexpr int32_t VC_CLIENT = 0;

enum ViewWeapon : int32_t
{
    VC_RIFLE,
    VC_PISTOL,
    VC_SMG,
    VC_WEAPONS,
};

struct ViewPart
{
    const char *name;
    int32_t msec;
    int8_t forward;
    int8_t right;
    uint32_t buttons;
    ViewWeapon weapon;
    float yawSpeed;
};

static const ViewPart vc_parts[] = {
    { "stand", 1500, 0, 0, 0, VC_RIFLE, 0.0f },
    { "walk", 1500, 127, 0, 0, VC_RIFLE, 0.0f },
    { "stop", 700, 0, 0, 0, VC_RIFLE, 0.0f },
    { "sprint", 2500, 127, 0, BUTTON_SPRINT, VC_RIFLE, 0.0f },
    { "sprint_end", 1000, 127, 0, 0, VC_RIFLE, 0.0f },
    { "sprint2", 1500, 127, 0, BUTTON_SPRINT, VC_RIFLE, 30.0f },
    { "sprint_stop", 1000, 0, 0, 0, VC_RIFLE, 0.0f },
    { "aim", 1200, 0, 0, BUTTON_ADS, VC_RIFLE, 0.0f },
    { "aim_turn", 1000, 0, 0, BUTTON_ADS, VC_RIFLE, 40.0f },
    { "aim_fire", 800, 0, 0, BUTTON_ADS | BUTTON_ATTACK, VC_RIFLE, 0.0f },
    { "aim_walk", 1000, 127, 0, BUTTON_ADS, VC_RIFLE, 0.0f },
    { "aim_end", 800, 0, 0, 0, VC_RIFLE, 0.0f },
    { "to_pistol", 2500, 0, 0, 0, VC_PISTOL, 0.0f },
    { "pistol_aim", 1000, 0, 0, BUTTON_ADS, VC_PISTOL, 0.0f },
    { "pistol_sprint", 1500, 127, 0, BUTTON_SPRINT, VC_PISTOL, 0.0f },
    { "to_smg_walk", 2500, 127, 0, 0, VC_SMG, 0.0f },
    { "smg_fire", 700, 0, 0, BUTTON_ATTACK, VC_SMG, 0.0f },
    { "reload", 3500, 0, 0, BUTTON_RELOAD, VC_SMG, 0.0f },
    { "sprint_swap", 1500, 127, 0, BUTTON_SPRINT, VC_RIFLE, 0.0f },
    { "sprint_aim", 1500, 127, 0, BUTTON_ADS, VC_RIFLE, 0.0f },
    { "crouch", 1500, 0, 0, BUTTON_CROUCH, VC_RIFLE, 0.0f },
    { "crouch_walk", 1500, 127, 0, BUTTON_CROUCH, VC_RIFLE, 0.0f },
    { "crouch_aim", 1200, 0, 0, BUTTON_CROUCH | BUTTON_ADS, VC_RIFLE, 0.0f },
    { "get_up", 1000, 0, 0, 0, VC_RIFLE, 0.0f },
    { "back", 1500, -127, 0, 0, VC_RIFLE, 0.0f },
    { "left", 1500, 0, -127, 0, VC_RIFLE, 0.0f },
    { "jump", 1500, 127, 0, BUTTON_JUMP, VC_RIFLE, 0.0f },
    { "melee", 1500, 0, 0, BUTTON_MELEE, VC_RIFLE, 0.0f },
};

// ---- the other side ----

struct ViewSettings
{
    const char *gameFolder = nullptr;
    const char *only = nullptr;
    const char *pictures = nullptr;
    int32_t pictureEvery = 0;
    int32_t frameMsec = 16;
    int32_t bolt = 0;
    bool isTraced = false;
};
static ViewSettings vc_settings;
static std::unique_ptr<bgs_t> vc_serverBgs;
static playerState_t vc_serverPS;
static usercmd_t vc_serverOldCmd;
static usercmd_t vc_cmds[128];
static int32_t vc_cmdNumber;
static std::unique_ptr<snapshot_t> vc_snapshots[4];
static int32_t vc_snapshotNumber;
static std::map<int32_t, std::string> vc_configStrings;
static CgUserCmdValues vc_cmdValues;
static int32_t vc_weapons[VC_WEAPONS];
static RecordFile vc_record;

struct SceneObject
{
    DObj_s *obj;
    const cpose_t *pose;
    int32_t entnum;
};
static std::vector<SceneObject> vc_scene;
static refdef_t vc_refdef;

static void RunServerCommand(const usercmd_t &cmd, int32_t serverTime)
{
    bgs_t *const before = bgs;
    bgs = vc_serverBgs.get();
    bgs->time = bgs->latestSnapshotTime = serverTime;
    bgs->frametime = VC_SERVER_MSEC;
    pmove_t pm;
    std::memset((void *)&pm, 0, sizeof(pm));
    pm.ps = &vc_serverPS;
    pm.cmd = cmd;
    pm.oldcmd = vc_serverOldCmd;
    pm.tracemask = MASK_PLAYERSOLID;
    pm.handler = PMOVE_HANDLER_SERVER;
    vc_serverPS.speed = BG_GetPlayerSpeed(&vc_serverPS);
    Pmove(&pm, false);
    vc_serverOldCmd = cmd;
    bgs = before;
}

static void SendSnapshot(int32_t serverTime)
{
    ++vc_snapshotNumber;
    std::unique_ptr<snapshot_t> &snap = vc_snapshots[vc_snapshotNumber & 3];
    if (!snap)
        snap = std::make_unique<snapshot_t>();
    std::memset((void *)snap.get(), 0, sizeof(*snap));
    snap->serverTime = serverTime;
    snap->ps = vc_serverPS;
    snap->numClients = 1;
    clientState_t &cs = snap->clients[0];
    cs.clientIndex = VC_CLIENT;
    cs.team = TEAM_AXIS;
    cs.modelindex = 1;
    cs.attachModelIndex[0] = 2;
    std::snprintf(cs.name, sizeof(cs.name), "player");
}

// ---- the engine around the client game ----

static std::vector<uint8_t> vc_skeletonMemory;
static size_t vc_skeletonUsed;
static int32_t vc_skeletonTime = 1;

static bool VC_CreateSkeleton(DObj_s *obj)
{
    if (DObjSkelExists(obj, vc_skeletonTime))
        return true;
    DObjClearSkel(obj);
    const size_t size = (DObjGetAllocSkelSize(obj) + 15) & ~(size_t)15;
    uint8_t *const memory = (uint8_t *)(((uintptr_t)vc_skeletonMemory.data() + 15) & ~(uintptr_t)15);
    DObjCreateSkel(obj, (DObjAnimMat *)(memory + vc_skeletonUsed), vc_skeletonTime);
    vc_skeletonUsed += size;
    return true;
}

static void DoControllers(const cpose_t *pose, DObj_s *obj, uint32_t *partBits)
{
    uint32_t oldAnimBits[DOBJ_MAX_PART_BITS];
    std::memcpy(oldAnimBits, obj->skel.partBits.anim, sizeof(oldAnimBits));
    if (pose->eType == ET_PLAYER && pose->info.player.control)
        BG_Player_DoControllers((const clientControllers_t *)pose->info.player.control, obj, partBits);
    BG_DoBaseOriginController(pose->origin, pose->angles, cg.refdef.viewOffset, obj, oldAnimBits);
}

static uint64_t DoNothing()
{
    return 0;
}

template <typename... Args> static float ReturnZero(Args...)
{
    return 0.0f;
}

template <typename... Args> static const char *ReturnNoText(Args...)
{
    return "";
}

static void RecordCamera(const refdef_t *refdef);

// An effect that hangs on the muzzle. Those are left out of the first update of the effects (FX_UpdateNonDependent).
static void AskForMuzzle()
{
    DObj_s *const obj = CG_GetClientDObj(VC_CLIENT);
    uint8_t bone = 0xFE;
    if (!vc_settings.bolt || !obj || !DObjGetBoneIndex(obj, Zone_InternString("tag_flash"), &bone))
        return;
    if (vc_settings.bolt == 1)
    {
        float axis[3][3], origin[3];
        CG_DObjGetWorldBoneMatrix(&cg.predictedPlayerEntity.pose, obj, bone, axis, origin);
        if (vc_record.file)
            vc_record.Write("MUZZ", &obj->skel.mat[bone], sizeof(DObjAnimMat));
        return;
    }
    uint32_t partBits[DOBJ_MAX_PART_BITS] = {};
    partBits[bone >> 5] = 0x80000000u >> (bone & 31);
    CG_DObjCalcPose(&cg_entities[VC_CLIENT].pose, obj, partBits);
    if (vc_record.file)
        vc_record.Write("MUZZ", &obj->skel.mat[bone], sizeof(DObjAnimMat));
}

static cgameImport_t MakeImports()
{
    cgameImport_t import;
    void *functions[sizeof(import) / sizeof(void *)];
    std::fill(std::begin(functions), std::end(functions), (void *)DoNothing);
    std::memcpy((void *)&import, functions, sizeof(import));

    import.print = [](int32_t, const char *text) { if (vc_settings.isTraced) printf("  %s", text); };
    import.printWarning = [](int32_t, const char *text) { printf("  warning: %s", text); };
    import.printError = [](int32_t, const char *text) { printf("  error: %s", text); };
    import.error = [](const char *text) { throw std::runtime_error(text); };
    import.dvarText = ReturnNoText;
    import.commandArg = ReturnNoText;
    import.commandArgv = ReturnNoText;
    import.localize = [](const char *text) { return text; };
    import.localizeMessage = [](const char *text, const char *) { return text; };
    import.replaceConversion = [](const char *text, const char *) { return text; };
    import.mapDisplayNameAtStart = ReturnNoText;
    import.getSurfaceTypeName = Com_SurfaceTypeToName;
    import.getHudMenuBlur = ReturnZero;
    import.getMenuBlur = ReturnZero;
    import.getViewableWidth = [] { return 640.0f; };
    import.getVisibility = [](const float *, const float *) { return 1.0f; };
    import.findLowercaseString = [](const char *text) {
        std::string lower = text;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](char c) { return (char)tolower((uint8_t)c); });
        return (uint32_t)Zone_InternString(lower.c_str());
    };
    import.internString = [](const char *text) { return (uint32_t)Zone_InternString(text); };
    import.connectionState = [] { return 10; };
    import.getConfigString = [](int32_t index) {
        const auto found = vc_configStrings.find(index);
        return found == vc_configStrings.end() ? "" : found->second.c_str();
    };
    import.getCurrentSnapshotNumber = [](int32_t, int32_t *number, int32_t *serverTime) {
        *number = vc_snapshotNumber;
        *serverTime = vc_snapshots[vc_snapshotNumber & 3] ? vc_snapshots[vc_snapshotNumber & 3]->serverTime : 0;
    };
    import.getSnapshot = [](int32_t, int32_t number, snapshot_t *snap) {
        if (vc_snapshotNumber - number >= 4 || !vc_snapshots[number & 3])
            return false;
        *snap = *vc_snapshots[number & 3];
        return true;
    };
    import.getCurrentCmdNumber = [](int32_t) { return vc_cmdNumber; };
    import.getUserCmd = [](int32_t, int32_t number, usercmd_t *cmd) {
        if (number > vc_cmdNumber || number <= vc_cmdNumber - 128)
            return false;
        *cmd = vc_cmds[number & 127];
        return true;
    };
    import.setUserCmdValues = [](const CgUserCmdValues &values) { vc_cmdValues = values; };
    import.getDisplay = [](int32_t *width, int32_t *height, float *aspect) {
        *width = 1280;
        *height = 720;
        *aspect = 1280.0f / 720.0f;
    };
    import.trace = TraceFloor;
    import.getEntityPose = CG_GetEntityPose;
    import.registerModel = [](const char *name) { return (XModel *)DB_FindXAssetHeader(ASSET_TYPE_XMODEL, name); };
    import.clearSkeletons = [] {
        vc_skeletonUsed = 0;
        ++vc_skeletonTime;
        Com_ClientDObjClearAllSkel();
    };
    import.createSkel = VC_CreateSkeleton;
    import.addDObjToScene = [](DObj_s *obj, const cpose_t *pose, int32_t entnum, uint32_t, const float *, float) {
        vc_scene.push_back({ obj, pose, entnum });
    };
    import.finishEffects = [](int32_t) { AskForMuzzle(); };
    import.setEffectsCamera = RecordCamera;
    import.renderScene = [](const refdef_t *refdef) { vc_refdef = *refdef; };
    import.freeIKEntity = [](int32_t entnum) { IK_FreeEntity(entnum, false); };

    import.Pmove = Pmove;
    import.updateViewAngles = [](playerState_t *ps, float msec, const usercmd_t *cmd) {
        PM_UpdateViewAngles(ps, msec, cmd, PMOVE_HANDLER_CLIENT);
    };
    import.playerStateToEntityState = [](playerState_t *ps, entityState_t *s, bool snap, bool handler) {
        BG_PlayerStateToEntityState(ps, s, snap, handler);
    };
    import.evaluateTrajectory = BG_EvaluateTrajectory;
    import.getWeaponIndexForName = [](const char *name) { return BG_GetWeaponIndexForName(name, nullptr); };
    import.getNumWeapons = BG_GetNumWeapons;
    import.getNumAmmoClips = BG_GetNumAmmoClips;
    import.getFirstAvailableOffhand = BG_GetFirstAvailableOffhand;
    import.getWeaponDef = [](int32_t weapon) { return BG_GetWeaponDef((uint32_t)weapon); };
    import.getPlayerTypeViewKick = [](int32_t playerType, float *scale, float *max) {
        if (const PlayerTypeDef *def = BG_GetPlayerTypeDef(playerType))
        {
            *scale = def->viewKickScale;
            *max = def->viewKickMax;
        }
    };
    import.getPlayerTypeBreathHoldTime = [](int32_t) { return BG_GetPlayerBreathHoldTime(&cg.predictedPlayerState); };
    import.weaponFireRecoil = BG_WeaponFireRecoil;
    import.getTotalAmmoReserve = BG_GetTotalAmmoReserve;
    import.getSprintLeft = PM_GetSprintLeft;
    import.getSprintTime = [](const playerState_t *ps) {
        const PlayerTypeDef *def = BG_GetPlayerTypeDef(ps->curPlayerType);
        return def ? def->sprintTime : bgv.player_sprintTime.value;
    };
    import.getSpreadForWeapon = BG_GetSpreadForWeapon;
    import.isCrouchingAnim = [](int32_t anim) { return BG_IsCrouchingAnim(anim & ~ANIM_TOGGLE_BIT); };
    import.isWalkingAnim = [](int32_t anim) { return BG_IsWalkingAnim(anim & ~ANIM_TOGGLE_BIT); };
    import.setBulletEndpos = BG_SetBulletEndpos;
    import.advanceTrace = BG_AdvanceTrace;
    import.usesSniperScope = BG_UsingSniperScope;
    import.coverUsesSniperScope = Cover_IsUsingSniperButNotADS;
    import.isCoverAimingWithScope = BG_UsingSniperScope;
    import.coverDashFov = Cover_GetDashFov;
    import.coverMoveAimFade = Cover_GetMoveAimPlayerAlpha;
    import.coverShowsReticle = Cover_ShowsReticle;
    import.coverCanFire = Cover_CanFire;
    import.getCoverCameraPos = Cover_GetCameraPos;
    import.getTowardCoverYaw = Cover_GetTowardSurfaceYaw;
    import.looksAwayFromCover = Cover_ShouldEnterModeMoveAim;
    import.isYawInCoverAimRange = Cover_IsYawInAimRange;
    import.isViewInCoverCornerRange = Cover_IsViewInCornerRange;
    import.getAngleAroundCover = Cover_GetAngleAroundWall;
    import.createPlayerAnims = [] {
        bgs_t *const before = bgs;
        bgs = &cg.bgs;
        bgs->findEntityByTargetname = [](int32_t, uint32_t) { return ENTITYNUM_NONE; };
        BG_LoadPlayerAnims();
        bgs = before;
    };
    import.allocAnimTree = [](size_t size) { return calloc(1, size); };
    import.freeAnimTree = [](void *memory, size_t) { free(memory); };
    import.updatePlayerDObj = [](int32_t localClientNum, DObj_s *obj, const entityState_t *s, clientInfo_t *ci, bool ignores) {
        BG_UpdatePlayerDObj(localClientNum, obj, s, ci, ignores ? 0xFFFFFFFFu : 0u);
    };
    import.playerAnimation = BG_PlayerAnimation;
    import.coverPlayerAnim = [](int32_t localClientNum, const centity_t *cent, clientInfo_t *ci, int32_t msec) {
        Cover_UpdateAnims(localClientNum, &cent->nextState, ci, msec);
    };
    import.coverCleanup = Cover_Cleanup;
    import.playerDoControllersSetup = BG_Player_DoControllersSetup;
    import.doControllers = DoControllers;
    import.getPlayerModelPart = BG_GetPlayerModelPart;
    import.updateBobSway = BG_BobSway_Update;
    import.setClientBob = BG_SetClientBob;
    import.freeClientScriptData = [](clientInfo_t *ci) { Cover_FreeAnimData(&ci->cover); };
    import.updateIK = IK_UpdateTime;
    import.setIKTeleportTime = IK_RegisterTeleport;
    import.registerIKWeaponFire = IK_RegisterWeaponFire;
    import.byteToDir = [](uint8_t dir, float *out) { ByteToDir(dir, out); };
    return import;
}

// ---- pictures ----

struct Picture
{
    static constexpr int32_t WIDTH = 480;
    static constexpr int32_t HEIGHT = 270;
    std::vector<uint8_t> rgb = std::vector<uint8_t>(WIDTH * HEIGHT * 3, 70);
    std::vector<float> depth = std::vector<float>(WIDTH * HEIGHT, 1e30f);

    void Triangle(const float (&v)[3][3], const uint8_t *color)
    {
        const float area = (v[1][0] - v[0][0]) * (v[2][1] - v[0][1]) - (v[1][1] - v[0][1]) * (v[2][0] - v[0][0]);
        if (area == 0.0f)
            return;
        const auto range = [&](int32_t k, int32_t size, int32_t *low, int32_t *high) {
            *low = std::max(0, (int32_t)std::floor(std::min({ v[0][k], v[1][k], v[2][k] })));
            *high = std::min(size - 1, (int32_t)std::ceil(std::max({ v[0][k], v[1][k], v[2][k] })));
        };
        int32_t x0, x1, y0, y1;
        range(0, WIDTH, &x0, &x1);
        range(1, HEIGHT, &y0, &y1);
        for (int32_t y = y0; y <= y1; ++y)
        {
            for (int32_t x = x0; x <= x1; ++x)
            {
                const float px = (float)x + 0.5f, py = (float)y + 0.5f;
                float weight[3];
                for (int32_t i = 0; i < 3; ++i)
                {
                    const float *a = v[(i + 1) % 3], *b = v[(i + 2) % 3];
                    weight[i] = ((b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (px - a[0])) / area;
                }
                if (weight[0] < 0.0f || weight[1] < 0.0f || weight[2] < 0.0f)
                    continue;
                const float invDepth = weight[0] / v[0][2] + weight[1] / v[1][2] + weight[2] / v[2][2];
                const float z = 1.0f / invDepth;
                float &old = depth[(size_t)(y * WIDTH + x)];
                if (z >= old)
                    continue;
                old = z;
                std::memcpy(&rgb[(size_t)(y * WIDTH + x) * 3], color, 3);
            }
        }
    }

    void Save(const std::string &name) const
    {
        if (FILE *file = std::fopen(name.c_str(), "wb"))
        {
            std::fprintf(file, "P6\n%d %d\n255\n", WIDTH, HEIGHT);
            std::fwrite(rgb.data(), 1, rgb.size(), file);
            std::fclose(file);
        }
    }
};

static void AddBone(const DObjSkelMat &mat, float weight, const float *in, float *out)
{
    for (int32_t k = 0; k < 3; ++k)
        out[k] += weight * (in[0] * mat.axis[0][k] + in[1] * mat.axis[1][k] + in[2] * mat.axis[2][k] + mat.origin[k]);
}

static std::vector<float> SkinSurface(const XSurface &surface, const DObjSkelMat *mats)
{
    std::vector<float> out((size_t)surface.vertCount * 3);
    const auto boneMat = [&](uint32_t offset) -> const DObjSkelMat & {
        return *(const DObjSkelMat *)((const uint8_t *)mats + offset);
    };
    int32_t v = 0;
    if (!surface.deformed)
    {
        for (int32_t i = 0; i < surface.vertListCount; ++i)
            for (int32_t k = 0; k < surface.vertList[i].vertCount && v < surface.vertCount; ++k, ++v)
                AddBone(boneMat(surface.vertList[i].boneOffset), 1.0f, surface.verts0[v].xyz, &out[(size_t)v * 3]);
        return out;
    }
    const uint16_t *blend = surface.vertInfo.vertsBlend;
    for (int32_t bones = 1; bones <= 4; ++bones)
    {
        for (int32_t i = 0; i < surface.vertInfo.vertCount[bones - 1]; ++i, ++v, blend += 2 * bones - 1)
        {
            float first = 1.0f;
            for (int32_t b = 1; b < bones; ++b)
            {
                const float weight = (float)blend[2 * b] / 65536.0f;
                first -= weight;
                AddBone(boneMat(blend[2 * b - 1]), weight, surface.verts0[v].xyz, &out[(size_t)v * 3]);
            }
            AddBone(boneMat(blend[0]), first, surface.verts0[v].xyz, &out[(size_t)v * 3]);
        }
    }
    return out;
}

// origin: relative to viewOffset, as the bones are.
static void DrawObject(Picture *picture, DObj_s *obj, const float *origin, const float (*axis)[3], float tanX, float tanY,
    bool showFaded)
{
    static const uint8_t colors[][3] = { { 90, 110, 160 }, { 200, 160, 130 }, { 190, 190, 90 }, { 200, 90, 90 },
        { 90, 200, 120 }, { 200, 120, 220 } };
    uint32_t partBits[DOBJ_MAX_PART_BITS];
    std::fill(std::begin(partBits), std::end(partBits), 0xFFFFFFFFu);
    std::vector<DObjSkelMat> mats((size_t)obj->numBones);
    DObjGetSkelMats(obj, partBits, mats.data());
    int32_t firstBone = 0;
    for (int32_t m = 0; m < obj->numModels; ++m)
    {
        const XModel *const model = obj->models[m];
        const DObjSkelMat *const modelMats = &mats[(size_t)firstBone];
        firstBone += model->numBones;
        if (!showFaded && obj->fadeMask >> m & 1 && obj->fadeAlpha < 0.5f)
            continue;
        const XModelLodInfo &lod = model->lodInfo[0];
        for (int32_t s = 0; s < lod.numsurfs; ++s)
        {
            const XSurface &surface = model->surfs[lod.surfIndex + s];
            if (!surface.vertCount || !surface.verts0)
                continue;
            const std::vector<float> verts = SkinSurface(surface, modelMats);
            for (int32_t t = 0; t < surface.triCount; ++t)
            {
                float view[3][3], screen[3][3];
                bool isBehind = false;
                for (int32_t i = 0; i < 3; ++i)
                {
                    float delta[3];
                    Vec3Sub(&verts[(size_t)surface.triIndices[3 * t + i] * 3], origin, delta);
                    for (int32_t k = 0; k < 3; ++k)
                        view[i][k] = Vec3Dot(delta, axis[k]);
                    isBehind |= view[i][0] < 0.5f;
                    screen[i][0] = (1.0f - view[i][1] / view[i][0] / tanX) * 0.5f * Picture::WIDTH;
                    screen[i][1] = (1.0f - view[i][2] / view[i][0] / tanY) * 0.5f * Picture::HEIGHT;
                    screen[i][2] = view[i][0];
                }
                if (isBehind)
                    continue;
                float a[3], b[3], normal[3];
                Vec3Sub(view[1], view[0], a);
                Vec3Sub(view[2], view[0], b);
                Vec3Cross(a, b, normal);
                const float length = Vec3Length(normal);
                const float light = length > 0.0f ? 0.35f + 0.65f * std::fabs(normal[0] * 0.6f + normal[2] * 0.7f + normal[1] * 0.38f) / length : 0.4f;
                const uint8_t *const base = colors[m % 6];
                const uint8_t color[3] = { (uint8_t)((float)base[0] * std::min(light, 1.0f)),
                    (uint8_t)((float)base[1] * std::min(light, 1.0f)), (uint8_t)((float)base[2] * std::min(light, 1.0f)) };
                picture->Triangle(screen, color);
            }
        }
    }
}

// ---- what is kept of a frame ----

struct TagInView
{
    const char *name;
    bool isThere = false;
    float place[3]{}; // forward, left, up from the eye
    float last[3]{};
    float lastStep[3]{};
    int32_t frames = 0;
};
static TagInView vc_tags[] = { { "tag_weapon_right" }, { "tag_flash" }, { "j_wrist_ri" }, { "j_wrist_le" }, { "r_wrist" },
    { "l_wrist" }, { "head" } };

static std::string PlayingAnims(const XAnimTree_s *tree)
{
    std::string text;
    const auto visit = [&](const auto &self, uint32_t index) -> void {
        for (; index; index = g_xAnimInfo[index].next)
        {
            const XAnimInfo &info = g_xAnimInfo[index];
            if (info.animToModel)
            {
                char line[160];
                std::snprintf(line, sizeof(line), " %s:%.2f>%.2f@%.3fx%.2f", info.parts->name, info.state.weight,
                    info.state.goalWeight, info.state.currentAnimTime, info.state.rate);
                text += line;
            }
            else
            {
                char line[80];
                std::snprintf(line, sizeof(line), " [%d %.2f>%.2f", info.animIndex, info.state.weight, info.state.goalWeight);
                text += line;
                self(self, info.children);
                text += " ]";
            }
        }
    };
    if (tree && tree->children)
        visit(visit, tree->children);
    return text;
}

// The entries of the tree as they lie in memory, each behind its number.
static void RecordTree(uint32_t index)
{
    for (; index; index = g_xAnimInfo[index].next)
    {
        vc_record.Write("XNUM", &index, sizeof(index));
        vc_record.Write("XINF", &g_xAnimInfo[index], sizeof(XAnimInfo));
        if (!g_xAnimInfo[index].animToModel)
            RecordTree(g_xAnimInfo[index].children);
        else
            vc_record.WriteString(g_xAnimInfo[index].parts->name);
    }
}

static void RecordAnims(uint32_t index)
{
    for (; index; index = g_xAnimInfo[index].next)
    {
        if (g_xAnimInfo[index].animToModel)
            WriteAnim(vc_record, g_xAnimInfo[index].parts);
        else
            RecordAnims(g_xAnimInfo[index].children);
    }
}

// What does not change: the animation script, the weapons, the types of players.
static void RecordTables()
{
    const uint64_t place = (uint64_t)&cg.bgs;
    vc_record.Write("BASE", &place, sizeof(place));
    vc_record.Write("ANIM", &cg.bgs.animScriptData, sizeof(cg.bgs.animScriptData));
    for (int32_t i = 0; i < PLAYER_TYPE_COUNT; ++i)
        vc_record.Write("TYPE", BG_GetPlayerTypeDef(i), sizeof(PlayerTypeDef));
    for (int32_t i = 0; i < BG_GetNumWeapons(); ++i)
    {
        const WeaponDef *const weapDef = BG_GetWeaponDef((uint32_t)i);
        vc_record.Write("WEAP", weapDef, sizeof(*weapDef));
        vc_record.WriteString(weapDef->szInternalName);
        vc_record.WriteString(weapDef->szPlayerAnimWeaponName);
        for (const char *const name : weapDef->szXAnims)
            vc_record.WriteString(name);
    }
}

// The camera is placed, nothing is drawn yet: only some bones are there.
static void RecordCamera(const refdef_t *refdef)
{
    const DObj_s *const obj = CG_GetClientDObj(VC_CLIENT);
    if (!vc_record.file || !obj || !obj->skel.mat)
        return;
    vc_record.Write("REF1", refdef, sizeof(*refdef));
    vc_record.Write("BIT1", &obj->skel.partBits, sizeof(obj->skel.partBits));
    vc_record.Write("BON1", obj->skel.mat, sizeof(DObjAnimMat) * obj->numBones);
}

static void RecordFrame(const ViewPart &part, DObj_s *obj)
{
    if (!vc_record.file)
        return;
    for (int32_t i = 0; i < obj->numModels; ++i)
        WriteModel(vc_record, obj->models[i]);
    if (obj->tree)
        RecordAnims(obj->tree->children);
    const int32_t times[4] = { cg.time, cg.frametime, cg.snap->serverTime, cg.nextSnap->serverTime };
    vc_record.Write("FRAM", part.name, std::strlen(part.name) + 1);
    vc_record.Write("TIME", times, sizeof(times));
    vc_record.Write("UCMD", &vc_cmds[vc_cmdNumber & 127], sizeof(usercmd_t));
    vc_record.Write("PS__", &cg.predictedPlayerState, sizeof(playerState_t));
    vc_record.Write("SNPS", &cg.nextSnap->ps, sizeof(playerState_t));
    vc_record.Write("PENT", &cg.predictedPlayerEntity, sizeof(centity_t));
    vc_record.Write("CENT", &cg_entities[VC_CLIENT], sizeof(centity_t));
    vc_record.Write("CI__", &cg.bgs.clientinfo[VC_CLIENT], sizeof(clientInfo_t));
    vc_record.Write("REFD", &vc_refdef, sizeof(refdef_t));
    if (obj->tree)
        RecordTree(obj->tree->children);
    const std::string anims = PlayingAnims(obj->tree);
    vc_record.Write("ANMS", anims.c_str(), anims.size() + 1);
    std::string models;
    for (int32_t i = 0; i < obj->numModels; ++i)
        models += std::string(obj->models[i]->name) + "\n";
    vc_record.Write("MODL", models.c_str(), models.size() + 1);
    vc_record.Write("BONE", obj->skel.mat, sizeof(DObjAnimMat) * obj->numBones);
}

static int32_t vc_jumps;

static void LookAtFrame(const ViewPart &part, int32_t partTime, int32_t frame)
{
    DObj_s *const obj = CG_GetClientDObj(VC_CLIENT);
    if (!obj)
        throw std::runtime_error("the player has no model");
    uint32_t partBits[DOBJ_MAX_PART_BITS] = {};
    for (int32_t i = 0; i < obj->numBones; ++i)
        PartBits_Set(partBits, i);
    CG_DObjCalcPose(&cg.predictedPlayerEntity.pose, obj, partBits);
    RecordFrame(part, obj);

    float eye[3];
    Vec3Sub(vc_refdef.vieworg, cg.refdef.viewOffset, eye);
    const playerState_t &ps = cg.predictedPlayerState;
    std::string jumps;
    for (TagInView &tag : vc_tags)
    {
        uint8_t bone = 0xFE;
        const bool wasThere = tag.isThere;
        tag.isThere = DObjGetBoneIndex(obj, Zone_InternString(tag.name), &bone);
        if (!tag.isThere)
            continue;
        float delta[3];
        Vec3Sub(obj->skel.mat[bone].trans, eye, delta);
        for (int32_t k = 0; k < 3; ++k)
            tag.place[k] = Vec3Dot(delta, vc_refdef.viewaxis[k]);
        float step[3], change[3];
        Vec3Sub(tag.place, tag.last, step);
        Vec3Sub(step, tag.lastStep, change);
        if (wasThere && Vec3Length(change) > 1.5f)
        {
            char text[96];
            std::snprintf(text, sizeof(text), " %s %.1f", tag.name, Vec3Length(change));
            jumps += text;
        }
        Vec3Copy(tag.place, tag.last);
        Vec3Copy(step, tag.lastStep);
    }
    if (!jumps.empty())
        ++vc_jumps;
    if (vc_settings.isTraced || !jumps.empty())
    {
        const auto animName = [](int32_t anim) { return cg.bgs.animScriptData.animations[anim & ~ANIM_TOGGLE_BIT].name; };
        if (vc_settings.isTraced)
            printf("legs %s, torso %s, timers %d %d\n", animName(ps.legsAnim), animName(ps.torsoAnim), ps.legsTimer, ps.torsoTimer);
        printf("%-14s %5d %s weapon %d/%d state %d time %d ads %.2f sprint %.2f flags %X\n", part.name, partTime,
            jumps.empty() ? "" : "JUMP", ps.weapon, cg.bgs.clientinfo[VC_CLIENT].iDObjWeapon, ps.weaponstate, ps.weaponTime,
            ps.fWeaponPosFrac, cg.bgs.clientinfo[VC_CLIENT].bobSway.sprintFrac, ps.pm_flags);
        if (!jumps.empty())
            printf("    %s\n", jumps.c_str());
        if (vc_settings.isTraced)
        {
            printf("    eye %.2f %.2f %.2f from feet, fov %.3f, origin %.2f %.2f %.2f\n   ", vc_refdef.vieworg[0] - ps.origin[0],
                vc_refdef.vieworg[1] - ps.origin[1], vc_refdef.vieworg[2] - ps.origin[2], vc_refdef.tanHalfFovX,
                ps.origin[0], ps.origin[1], ps.origin[2]);
            for (const TagInView &tag : vc_tags)
                if (tag.isThere)
                    printf(" %s (%.2f %.2f %.2f)", tag.name, tag.place[0], tag.place[1], tag.place[2]);
            printf("\n   %s\n", PlayingAnims(obj->tree).c_str());
        }
    }
    if (vc_settings.pictures && frame % vc_settings.pictureEvery == 0)
    {
        char name[64];
        std::snprintf(name, sizeof(name), "/%05d_%s_%d", frame, part.name, partTime);
        Picture inside, outside;
        for (const SceneObject &object : vc_scene)
            if (object.entnum == VC_CLIENT && object.obj->skel.mat)
                DrawObject(&inside, object.obj, eye, vc_refdef.viewaxis, vc_refdef.tanHalfFovX, vc_refdef.tanHalfFovY, false);
        inside.Save(std::string(vc_settings.pictures) + name + "_a.ppm");
        // From his right side in front, 110 units away
        const float angles[3] = { 8.0f, AngleNormalize360(cg.predictedPlayerState.viewangles[YAW] + 130.0f), 0.0f };
        float axis[3][3], from[3], middle[3];
        AnglesToAxis(angles, axis);
        Vec3Sub(cg.predictedPlayerEntity.pose.origin, cg.refdef.viewOffset, middle);
        middle[2] += 38.0f;
        Vec3Mad(middle, -110.0f, axis[0], from);
        DrawObject(&outside, obj, from, axis, 0.75f, 0.42f, true);
        outside.Save(std::string(vc_settings.pictures) + name + "_b.ppm");
    }
}

// ---- the run ----

static void VC_GiveWeapon(playerState_t *ps, ViewWeapon slot, const char *name)
{
    const int32_t weapon = BG_GetWeaponIndexForName(name, nullptr);
    const WeaponDef *const weapDef = BG_GetWeaponDef((uint32_t)weapon);
    if (!weapon || std::strcmp(weapDef->szInternalName, name))
        throw std::runtime_error(std::string("no weapon ") + name);
    vc_weapons[slot] = weapon;
    if (vc_settings.isTraced)
    {
        printf("%s, animations \"%s\", class %d, raise %d drop %d ads in %d out %d sprint %d %d %d\n", name,
            BG_GetPlayerAnimTypeName(weapDef->playerAnimType), weapDef->weapClass, weapDef->iRaiseTime, weapDef->iDropTime,
            weapDef->iAdsTransInTime, weapDef->iAdsTransOutTime, weapDef->sprintInTime, weapDef->sprintLoopTime,
            weapDef->sprintOutTime);
        for (size_t i = 0; i < std::size(weapDef->szXAnims); ++i)
            if (weapDef->szXAnims[i] && weapDef->szXAnims[i][0])
                printf("  %d %s\n", (int32_t)i, weapDef->szXAnims[i]);
    }
    ps->weapons[weapon >> 5] |= 1u << (weapon & 31);
    ps->ammoclip[weapDef->iClipIndex] = weapDef->iClipSize;
    ps->ammo[weapDef->iAmmoIndex] = weapDef->iClipSize * 4;
}

static void SpawnPlayer(const float *origin)
{
    playerState_t &ps = vc_serverPS;
    std::memset((void *)&ps, 0, sizeof(ps));
    ps.clientNum = VC_CLIENT;
    ps.pm_type = PM_NORMAL;
    ps.otherFlags = 4;
    ps.gravity = 800;
    ps.groundEntityNum = ENTITYNUM_NONE;
    ps.viewlocked_entNum = ENTITYNUM_NONE;
    ps.movementLinkEntityNumber = ENTITYNUM_NONE;
    ps.throwBackGrenadeOwner = ENTITYNUM_NONE;
    ps.viewHeightTarget = 60;
    ps.viewHeightCurrent = 60.0f;
    ps.moveSpeedScaleMultiplier = 1.0f;
    ps.dofNearBlur = 5.0f;
    ps.dofFarBlur = 1.5f;
    ps.stats[STAT_HEALTH] = ps.stats[STAT_MAX_HEALTH] = 100;
    ps.stats[STAT_SPAWN_COUNT] = 1;
    ps.commandTime = VC_START_TIME - 100;
    Vec3Copy(origin, ps.origin);
    VC_GiveWeapon(&ps, VC_RIFLE, "scar_mp");
    VC_GiveWeapon(&ps, VC_PISTOL, "p99_mp");
    VC_GiveWeapon(&ps, VC_SMG, "mp5_mp");
    ps.weapon = (uint32_t)vc_weapons[VC_RIFLE];
}

static void LoadZones()
{
    const XZoneInfo configuration[] = { { "configuration_mp", 0, 0 } };
    DB_LoadXAssets(configuration, 1, false);
    DB_SyncXAssets();
    const XZoneInfo code[] = { { "code_post_gfx_mp", 0, 0 } };
    DB_LoadXAssets(code, 1, true);
    DB_SyncXAssets();
    const XZoneInfo common[] = { { "common_mp", 17, 0 }, { "ui_mp", 34, 0 } };
    DB_LoadXAssets(common, 2, true);
    DB_SyncXAssets();
    const XZoneInfo level[] = { { "mp_docks", 2, 2 } };
    DB_LoadXAssets(level, 1, false);
    DB_SyncXAssets();
}

static void SetUpView()
{
    LoadZones();
    XAnimInit();
    DObjInit();
    vc_skeletonMemory.resize(0x200000);
    BG_RegisterDvars({});
    BG_LoadPlayerTypes();
    BG_LoadDefaultWeaponDef();
    BG_LoadPenetrationDepthTable();
    BG_ConnectPlayerAnims();
    uint32_t checksum;
    CM_LoadMap("maps/mp/mp_docks.d3dbsp", &checksum);
    CM_LinkWorld();
    const float origin[3] = { 0.0f, 0.0f, VC_FLOOR + 0.125f };

    vc_serverBgs = std::make_unique<bgs_t>();
    bgs = vc_serverBgs.get();
    std::memset((void *)bgs, 0, sizeof(*bgs));
    bgs->isServer = true;
    bgs->anim_user = 1;
    bgs->getLocalClientNum = [](const pmove_t *) { return -1; };
    bgs->isInFirstPerson = [](int32_t, int32_t) { return false; };
    static entityState_t entityState;
    bgs->getEntityState = [](int32_t, int32_t) { return &entityState; };
    bgs->getEntityOriginAngles = [](int32_t, int32_t, float *, float *) { return false; };
    bgs->findEntityByTargetname = [](int32_t, uint32_t) { return ENTITYNUM_NONE; };
    bgs->getDObj = [](int32_t, int32_t) -> DObj_s * { return nullptr; };
    bgs->weaponChanged = [](playerState_t *, int32_t, int32_t) {};
    bgs->notify = [](int32_t, int32_t, uint32_t, int32_t, ...) {};
    bgs->playSound = [](int32_t, int32_t, const float *, const char *) {};
    bgs->animScriptData.soundAlias = [](const char *) { return 0; };
    bgs->animScriptData.playSoundAlias = [](int32_t, int32_t) {};
    PmoveHandler server{};
    server.trace = TraceFloor;
    BG_SetPmoveHandler(PMOVE_HANDLER_SERVER, server);
    PmoveHandler client{};
    client.trace = TraceFloor;
    BG_SetPmoveHandler(PMOVE_HANDLER_CLIENT, client);
    SpawnPlayer(origin); // before the animations: they know the weapons
    BG_LoadPlayerAnims();
    vc_serverBgs->clientinfo[VC_CLIENT].infoValid = 1;
    bgs = nullptr;

    vc_configStrings[CS_SERVERINFO] = "\\sv_hostname\\check\\g_gametype\\dm\\sv_maxclients\\12\\mapname\\mp_docks";
    vc_configStrings[CS_GAME_VERSION] = "cod";
    vc_configStrings[CS_MODELS + 1] = "mp_mi6_body_2";
    vc_configStrings[CS_MODELS + 2] = "mp_mi6_head_1";
    CG_SetImports(MakeImports());
    CG_RegisterDvars();
    IK_ConnectHooks();
}

static void RunView()
{
    SetUpView();
    CG_Init(0, 0, 0, VC_CLIENT);
    if (vc_record.file)
        RecordTables();
    const int32_t msec = vc_settings.frameMsec;
    int32_t now = VC_START_TIME;
    int32_t nextServerFrame = VC_START_TIME;
    float yaw = 0.0f;
    int32_t frame = 0;
    vc_cmdValues.weapon = vc_serverPS.weapon;
    for (const ViewPart &part : vc_parts)
    {
        const bool isWanted = !vc_settings.only || std::strstr(part.name, vc_settings.only);
        const bool wasTraced = vc_settings.isTraced;
        vc_settings.isTraced = wasTraced && isWanted;
        for (int32_t partTime = 0; partTime < part.msec; partTime += msec)
        {
            now += msec;
            yaw = AngleNormalize360(yaw + part.yawSpeed * (float)msec * 0.001f);
            // The weapon key, as CG_SelectWeaponIndex
            const int32_t weapon = vc_weapons[part.weapon];
            if (cg.snap && partTime == 0 && cg.weaponSelect != weapon)
                CG_SelectWeaponIndex(0, (uint32_t)weapon);
            usercmd_t cmd = {};
            cmd.serverTime = now;
            const bool isTap = part.buttons & (BUTTON_JUMP | BUTTON_MELEE | BUTTON_RELOAD);
            cmd.buttons = isTap && partTime > 150 ? 0 : part.buttons;
            cmd.weapon = (int16_t)(cg.snap ? vc_cmdValues.weapon : vc_serverPS.weapon);
            cmd.forwardmove = part.forward;
            cmd.rightmove = part.right;
            cmd.angles[YAW] = (int32_t)((yaw - cg.predictedPlayerState.delta_angles[YAW]) * (65536.0f / 360.0f)) & 0xFFFF;
            vc_cmds[++vc_cmdNumber & 127] = cmd;
            // The command is with the server 20 ms later
            for (int32_t number = std::max(vc_cmdNumber - 16, 1); number <= vc_cmdNumber; ++number)
            {
                const usercmd_t &sent = vc_cmds[number & 127];
                if (sent.serverTime <= now - 20 && sent.serverTime > vc_serverOldCmd.serverTime)
                    RunServerCommand(sent, nextServerFrame);
            }
            while (now + VC_SERVER_MSEC >= nextServerFrame)
            {
                SendSnapshot(nextServerFrame);
                nextServerFrame += VC_SERVER_MSEC;
            }
            vc_scene.clear();
            cgi.clearSkeletons();
            IK_BeginFrame();
            if (!CG_DrawActiveFrame(0, now, DEMO_TYPE_NONE, CUBEMAPSHOT_NONE, 0, 1))
                continue;
            bgs = &cg.bgs;
            LookAtFrame(part, partTime, isWanted ? frame : 1);
            bgs = nullptr;
            ++frame;
        }
        vc_settings.isTraced = wasTraced;
    }
    printf("%d frames of %d ms, %d with a jump\n", frame, msec, vc_jumps);
    CG_Shutdown(0);
    BG_ShutdownWeapons();
    CM_Shutdown();
    DB_ShutdownXAssets();
}

} // namespace qos

int main(int argc, char **argv)
{
    using namespace qos;
    if (argc < 2)
    {
        printf("suqos_viewcheck <game folder> [-msec <frame>] [-only <part>] [-record <file>] [-pictures <folder> <every>] "
               "[-trace] [-bolt <0, 1 or 2>]\n");
        return 2;
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    vc_settings.gameFolder = argv[1];
    DBHooks dbHooks;
    dbHooks.basePath = [] { return vc_settings.gameFolder; };
    DB_SetHooks(dbHooks);
    CMHooks cmHooks;
    cmHooks.error = [](const char *text) { throw std::runtime_error(text); };
    CM_SetHooks(cmHooks);
    BGHooks bgHooks;
    bgHooks.error = [](const char *text) { throw std::runtime_error(text); };
    bgHooks.print = [](int32_t, const char *text) { printf("  game: %s", text); };
    BG_SetHooks(bgHooks);
    try
    {
        for (int i = 2; i < argc; ++i)
        {
            if (!std::strcmp(argv[i], "-msec") && i + 1 < argc)
                vc_settings.frameMsec = std::max(1, std::atoi(argv[++i]));
            else if (!std::strcmp(argv[i], "-only") && i + 1 < argc)
                vc_settings.only = argv[++i];
            else if (!std::strcmp(argv[i], "-record") && i + 1 < argc)
                vc_record.OpenFile(argv[++i]);
            else if (!std::strcmp(argv[i], "-pictures") && i + 2 < argc)
            {
                vc_settings.pictures = argv[++i];
                vc_settings.pictureEvery = std::max(1, std::atoi(argv[++i]));
            }
            else if (!std::strcmp(argv[i], "-bolt") && i + 1 < argc)
                vc_settings.bolt = std::atoi(argv[++i]);
            else if (!std::strcmp(argv[i], "-trace"))
                vc_settings.isTraced = true;
        }
        RunView();
    }
    catch (const std::exception &error)
    {
        printf("FAIL %s\n", error.what());
        return 1;
    }
    if (vc_record.file)
        std::fclose(vc_record.file);
    return 0;
}
