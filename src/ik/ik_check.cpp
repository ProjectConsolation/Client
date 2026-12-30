// suqos_ikcheck: the inverse kinematics on real poses, for a comparison with the DLL.
//   suqos_ikcheck <game folder> <output file> [seed]
// Each line of the output is one frame: what the IK was told, the pose before and after, and what it keeps.
// work/ik/compare.py gives the same input to the DLL's own code in an emulator and compares.

#include "bgame/bg_dvars.h"
#include "bgame/bg_math.h"
#include "bgame/bg_playertypes.h"
#include "bgame/bg_public.h"
#include "bgame/bg_weapons.h"
#include "database/zone/load_model.h"
#include "database/zone/load_weapon.h"
#include "database/zone/zone_assets.h"
#include "database/zone/zone_registry.h"
#include "database/zone/zone_stream.h"
#include "ik_local.h"
#include "xanim/dobj.h"
#include "xanim/xanim.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

static const char *s_ikGameFolder;
static FILE *s_ikOutput;
static std::unique_ptr<bgs_t> s_ikBgs;
static clientInfo_t s_ikClient;
static playerState_t s_ikPlayer;
static IKEntityInfo s_ikInfo;
static float s_ikFloor; // the only thing to hit: everything below it is solid

static IKTraceResult IKCheck_Trace(int32_t, const float *start, const float *end, float radius, uint32_t)
{
    const float distance = start[2] - radius - s_ikFloor;
    const float length = start[2] - end[2];
    if (distance <= 0.0f)
        return { 0.0f, true };
    return { length > distance ? distance / length : 1.0f, false };
}

static void WriteFloats(const char *name, const float *values, size_t count)
{
    std::fprintf(s_ikOutput, ",\"%s\":[", name);
    for (size_t i = 0; i < count; ++i)
        std::fprintf(s_ikOutput, i ? ",%.9g" : "%.9g", values[i]);
    std::fprintf(s_ikOutput, "]");
}

static void WriteInts(const char *name, std::initializer_list<int64_t> values)
{
    std::fprintf(s_ikOutput, ",\"%s\":[", name);
    bool first = true;
    for (const int64_t value : values)
    {
        std::fprintf(s_ikOutput, first ? "%lld" : ",%lld", (long long)value);
        first = false;
    }
    std::fprintf(s_ikOutput, "]");
}

static void *IKCheck_Alloc(size_t size)
{
    return calloc(1, size);
}

// ---- the players of the test ----

struct IKScenario
{
    const char *name;
    const char *anim;
    bool viewer;
    bool thirdPerson;
    bool server;
    uint32_t eFlags;
    uint32_t cover;
    uint32_t pmFlags;
    int32_t travType;
    bool crouching;
    bool fires;
    bool reloads;
    bool aims;
    bool moves;
    bool beforeLocal;
};

static const IKScenario s_ikScenarios[] = {
    { "stand", "foregrip_general_stand_idle", true, false, false, 0, 0, 0, 0, false, false, false, false, false, true },
    { "aim", "foregrip_general_stand_idle", true, false, false, 0, 0, 0, 0, false, true, false, true, false, true },
    { "walk", "foregrip_general_stand_idle", true, false, false, 0, 0, 0, 0, false, true, false, false, true, true },
    { "crouch", "pl_crouch_idle", true, false, false, EF_CROUCHING, 0, 0, 0, true, true, true, false, false, true },
    { "reload", "foregrip_general_stand_idle", true, false, false, 0, 0, 0, 0, false, false, true, false, true, true },
    { "outside", "foregrip_general_stand_idle", true, true, false, 0, 0, 0, 0, false, true, true, true, false, true },
    { "other", "pl_stand_idle", false, false, false, 0, 0, 0, 0, false, true, false, true, true, true },
    { "sprint", "pl_stand_idle", true, false, false, EF_SPRINTING, 0, PMF_SPRINTING, 0, false, false, false, false, true, true },
    { "traverse", "pl_stand_idle", true, false, false, EF_TRAVERSING, 0, PMF_TRAVERSING, TRAV_LADDER, false, false, false, false, false, true },
    { "pipe", "pl_stand_idle", true, false, false, EF_TRAVERSING, 0, PMF_TRAVERSING, TRAV_PIPE, false, false, false, false, false, true },
    { "after", "foregrip_general_stand_idle", true, false, false, 0, 0, 0, 0, false, true, false, false, false, false },
    { "server", "foregrip_general_stand_idle", false, true, true, 0, 0, 0, 0, false, true, false, true, false, true },
    { "cover", "pl_stand_idle", true, false, false, 0, COVER_IN_COVER, 0, 0, true, true, false, false, false, true },
    { "lowcover", "pl_stand_idle", true, false, false, 0, COVER_IN_COVER | COVER_MODE_AIM_LOW_COVER, 0, 0, true, true, false, true, false, true },
    { "corner", "pl_stand_idle", true, false, false, 0, COVER_IN_COVER | COVER_MODE_AIM, 0, 0, false, true, false, true, false, true },
    { "scripted", "pl_stand_idle", true, false, false, EF_SCRIPTED_ANIM, 0, 0, 0, false, false, false, false, false, true },
};

// Any weapon that is held in the hands
static int32_t PickWeapon(uint32_t number)
{
    std::vector<int32_t> weapons;
    for (int32_t i = 1; i < BG_GetNumWeapons(); ++i)
    {
        const weapClass_t weapClass = BG_GetWeaponDef((uint32_t)i)->weapClass;
        if ((weapClass >= WEAPCLASS_RIFLE && weapClass <= WEAPCLASS_PISTOL) || weapClass == WEAPCLASS_ROCKETLAUNCHER
            || weapClass == WEAPCLASS_PHONE)
            weapons.push_back(i);
    }
    return weapons.at(number % weapons.size());
}

static void WriteWeapon(const WeaponDef *weapDef)
{
    const auto offset = [&](const float *from, const float *to) { return (size_t)(to - from); };
    std::fprintf(s_ikOutput, ",\"weapon\":{\"name\":\"%s\",\"type\":\"%s\"", weapDef->szInternalName,
        BG_GetPlayerAnimTypeName(weapDef->playerAnimType));
    WriteInts("ints", { weapDef->weapClass, weapDef->aimDownSight, weapDef->overlayReticle != 0, weapDef->bSegmentedReload });
    WriteFloats("sway", &weapDef->swayMaxAngle, offset(&weapDef->swayMaxAngle, &weapDef->unknown_49C) + 1);
    WriteFloats("ik", weapDef->ikWeaponOffset, offset(weapDef->ikWeaponOffset, &weapDef->ikWristRightTwistRotDn) + 1);
    std::fprintf(s_ikOutput, "}");
}

static void WriteModel(const XModel *model)
{
    std::fprintf(s_ikOutput, "{\"model\":\"%s\",\"numBones\":%d,\"numRootBones\":%d,\"parents\":[", model->name,
        model->numBones, model->numRootBones);
    const int32_t children = model->numBones - model->numRootBones;
    for (int32_t i = 0; i < children; ++i)
        std::fprintf(s_ikOutput, i ? ",%d" : "%d", model->parentList[i]);
    std::fprintf(s_ikOutput, "]");
    WriteFloats("trans", model->trans[0], (size_t)children * 3);
    std::fprintf(s_ikOutput, "}\n");
}

static void RunScenario(XModel *model, const IKScenario &scenario, int32_t entityNum, uint32_t seed)
{
    std::mt19937 random(seed);
    const auto uniform = [&](float min, float max) {
        return min + (max - min) * (float)(random() / 4294967296.0);
    };
    XAnim_s *const anims = XAnimCreateAnims("ikcheck", 2, IKCheck_Alloc);
    XAnimBlend(anims, 0, "root", 1, 1, 0);
    XAnimCreate(anims, 1, scenario.anim);
    XAnimSetupSyncNodes(anims);
    XAnimTree_s *const tree = XAnimCreateTree(anims, IKCheck_Alloc);
    DObj_s obj = {};
    const DObjModel_s dobjModel = { model, 0, false };
    DObjCreate(&dobjModel, 1, tree, &obj, (uint32_t)entityNum + 1);
    obj.flags = scenario.server ? DOBJ_FLAG_SERVER : (scenario.viewer ? DOBJ_FLAG_LOCAL_PLAYER : 0);
    obj.localClientIndex = scenario.server ? -1 : 0;
    XAnimSetCompleteGoalWeight(&obj, 1, 1.0f, 0.0f, 1.0f, 0, 0, true);
    std::vector<DObjAnimMat> mats(DOBJ_MAX_PARTS);

    const int32_t weapon = PickWeapon((uint32_t)random());
    const WeaponDef *const weapDef = BG_GetWeaponDef((uint32_t)weapon);
    s_ikClient = {};
    s_ikPlayer = {};
    s_ikClient.iDObjWeapon = weapon;
    s_ikPlayer.weapon = weapon;
    int32_t time = 5000;
    float pitch = 0.0f, yaw = uniform(0.0f, 360.0f), legsYaw = yaw, ads = 0.0f;
    float origin[3] = { uniform(-500.0f, 500.0f), uniform(-500.0f, 500.0f), uniform(-50.0f, 50.0f) };
    float pitchSpeed = 0.0f, yawSpeed = 0.0f;
    constexpr int32_t frames = 60;
    for (int32_t frame = 0; frame < frames; ++frame)
    {
        const int32_t msec = 16 + (int32_t)(random() % 25);
        time += msec;
        const float seconds = (float)msec * 0.001f;
        if (frame % 12 == 0)
        {
            pitchSpeed = uniform(-150.0f, 150.0f);
            yawSpeed = frame % 24 ? uniform(-300.0f, 300.0f) : 0.0f;
        }
        pitch = bg_math::ClampFloat(pitch + pitchSpeed * seconds, -80.0f, 80.0f);
        yaw = bg_math::AngleNormalize360(yaw + yawSpeed * seconds);
        legsYaw = yaw + uniform(-3.0f, 3.0f) + (scenario.moves ? 20.0f : 0.0f);
        const float speed = scenario.moves ? 150.0f : 0.0f;
        if (scenario.moves)
            origin[0] += speed * seconds;
        ads = bg_math::ClampFloat(ads + (scenario.aims && frame > 20 ? seconds * 4.0f : -seconds * 4.0f), 0.0f, 1.0f);
        s_ikFloor = origin[2] + (frame < 30 ? 0.0f : -6.0f);

        s_ikInfo = {};
        s_ikInfo.isViewer = scenario.viewer;
        s_ikInfo.isClientSlot = scenario.viewer;
        s_ikInfo.externalView = scenario.thirdPerson || !scenario.viewer;
        s_ikInfo.hasEntity = true;
        s_ikInfo.viewPersBond = true;
        s_ikInfo.eFlags = scenario.eFlags;
        s_ikInfo.coverFlags = s_ikInfo.snapCoverFlags = s_ikInfo.stateCoverFlags = scenario.cover;
        s_ikInfo.crouching = scenario.crouching;
        s_ikInfo.pmType = scenario.viewer || scenario.server ? PM_NORMAL : -1;
        s_ikInfo.groundEntityNum = 1022;
        s_ikInfo.ps = scenario.viewer || scenario.server ? &s_ikPlayer : nullptr;
        s_ikInfo.ci = &s_ikClient;
        s_ikInfo.weapDef = weapDef;
        s_ikInfo.adsFrac = ads;
        bg_math::Vec3Set(s_ikInfo.viewAngles, pitch, yaw, uniform(-2.0f, 2.0f));
        bg_math::Vec3Set(s_ikInfo.velocity, speed, 0.0f, 0.0f);
        bg_math::Vec3Copy(origin, s_ikInfo.origin);
        s_ikInfo.yaw = yaw;
        s_ikPlayer.pm_flags = scenario.pmFlags;
        s_ikPlayer.coverState.flags = scenario.cover;
        s_ikPlayer.travState.type = (TraversalType)scenario.travType;
        s_ikPlayer.travState.anim = 2;
        const float side = uniform(-20.0f, 20.0f);
        std::memcpy(s_ikPlayer.travState.anonymous, &side, sizeof(side));
        s_ikPlayer.weaponstate = (weaponstate_t)(scenario.reloads && frame > 25 && frame < 50 ? 7 : 0);
        s_ikPlayer.weaponTime = (50 - frame) * 28;
        s_ikClient.legs.yawAngle = legsYaw;
        s_ikClient.torso.yawAngle = yaw + uniform(-3.0f, 3.0f);
        s_ikClient.torso.pitchAngle = pitch * 0.6f;
        bg_math::Vec3Copy(s_ikInfo.viewAngles, s_ikClient.playerAngles);
        s_ikClient.bobSway.adsFrac = ads;
        s_ikClient.bobSway.traverseFrac = scenario.travType ? 0.5f : 0.0f;
        s_ikClient.bobSway.sprintFrac = scenario.eFlags & EF_SPRINTING ? 0.7f : 0.0f;
        s_ikClient.bobSway.duckFrac = scenario.crouching ? 1.0f : 0.0f;
        s_ikClient.cover.bobCycle = frame * 9;
        s_ikClient.cover.speedXY = speed;

        XAnimSetTime(tree, 1, (float)frame / frames);
        DObjSkelClear(&obj);
        DObjCreateSkel(&obj, mats.data(), 1);
        uint32_t partBits[DOBJ_MAX_PART_BITS] = {};
        for (int32_t i = 0; i < obj.numBones; ++i)
            PartBits_Set(partBits, i);
        if (scenario.beforeLocal)
            DObjCalcAnim(&obj, partBits);
        else
            DObjCalcSkel(&obj, partBits); // without the IK, which has no hooks here
        const std::vector<DObjAnimMat> before(mats.begin(), mats.begin() + obj.numBones);

        const bool fires = scenario.fires && frame % 15 == 5;
        IK_UpdateTime(time, entityNum);
        if (fires)
            IK_RegisterWeaponFire(entityNum);
        IK_UpdateEntity(&obj, scenario.beforeLocal, partBits);

        std::fprintf(s_ikOutput, "{\"scenario\":\"%s\"", scenario.name);
        WriteInts("header", { frame, entityNum, time, scenario.beforeLocal, fires, scenario.viewer, scenario.thirdPerson,
            scenario.server, scenario.eFlags, scenario.cover, scenario.pmFlags, scenario.travType, scenario.crouching,
            s_ikPlayer.weaponstate, s_ikPlayer.weaponTime, s_ikClient.cover.bobCycle });
        const float values[] = { ads, pitch, yaw, s_ikInfo.viewAngles[2], speed, origin[0], origin[1], origin[2],
            s_ikFloor, side, legsYaw, s_ikClient.torso.yawAngle, s_ikClient.torso.pitchAngle,
            s_ikClient.bobSway.traverseFrac, s_ikClient.bobSway.sprintFrac, s_ikClient.bobSway.duckFrac };
        WriteFloats("values", values, std::size(values));
        if (!frame)
        {
            WriteWeapon(weapDef);
            std::fprintf(s_ikOutput, ",\"bones\":[");
            for (int32_t i = 0; i < model->numBones; ++i)
                std::fprintf(s_ikOutput, i ? ",\"%s\"" : "\"%s\"", DObjGetBoneName(&obj, i));
            std::fprintf(s_ikOutput, "]");
        }
        WriteFloats("before", (const float *)before.data(), before.size() * 8);
        WriteFloats("after", (const float *)mats.data(), before.size() * 8);
        std::fprintf(s_ikOutput, "}\n");
    }
    DObjFree(&obj);
}

static void SetUpGame()
{
    DBHooks dbHooks;
    dbHooks.basePath = [] { return s_ikGameFolder; };
    DB_SetHooks(dbHooks);
    BGHooks bgHooks;
    bgHooks.error = [](const char *text) { throw std::runtime_error(text); };
    BG_SetHooks(bgHooks);
    const XZoneInfo configuration[] = { { "configuration_mp", 0, 0 } };
    DB_LoadXAssets(configuration, 1, false);
    const XZoneInfo code[] = { { "code_post_gfx_mp", 0, 0 } };
    DB_LoadXAssets(code, 1, true);
    const XZoneInfo common[] = { { "common_mp", 17, 0 } };
    DB_LoadXAssets(common, 1, true);
    const XZoneInfo level[] = { { "mp_docks", 2, 2 } };
    DB_LoadXAssets(level, 1, false);
    DB_SyncXAssets();
    XAnimInit();
    DObjInit();
    s_ikBgs = std::make_unique<bgs_t>();
    bgs = s_ikBgs.get();
    std::memset((void *)bgs, 0, sizeof(*bgs));
    BG_RegisterDvars({});
    BG_LoadPlayerTypes();
    BG_LoadDefaultWeaponDef();
    std::vector<void *> assets(1024);
    const int32_t count = DB_GetAllXAssetOfType(ASSET_TYPE_WEAPON, assets.data(), (int32_t)assets.size());
    for (int32_t i = 0; i < count; ++i)
        BG_GetWeaponIndexForName(((const WeaponDef *)assets[(size_t)i])->szInternalName, nullptr);

    g_ikHooks.getEntityInfo = [](const IKState *, IKEntityInfo *info) {
        *info = s_ikInfo;
        return true;
    };
    g_ikHooks.getPlayerOfEntity = [](int32_t entityNum, bool) { return entityNum; };
    g_ikHooks.getFrameNum = [] { return 1; };
    g_ikHooks.canTrace = [] { return true; };
    g_ikHooks.trace = IKCheck_Trace;
    g_ikHooks.internString = [](const char *text) { return (uint32_t)Zone_InternString(text); };
    IKImport_InitVars(nullptr);
    IK_InitSystem();
}

static int RunIKCheck(const char *output, uint32_t seed)
{
    try
    {
        SetUpGame();
        s_ikOutput = std::fopen(output, "w");
        if (!s_ikOutput)
            throw std::runtime_error("the output file cannot be written");
        XModel *const model = (XModel *)DB_FindXAssetHeader(ASSET_TYPE_XMODEL, "mp_henchmen_05_body");
        if (!model)
            throw std::runtime_error("no body");
        WriteModel(model);
        int32_t entityNum = 0;
        for (const IKScenario &scenario : s_ikScenarios)
        {
            // Each has a state of its own; the numbers of clients end at 12, so they are used again.
            RunScenario(model, scenario, entityNum % STOCK_MAX_CLIENTS, seed + (uint32_t)entityNum);
            ++entityNum;
            if (entityNum % STOCK_MAX_CLIENTS == 0)
                IK_Shutdown();
        }
        std::fclose(s_ikOutput);
        DB_ShutdownXAssets();
        printf("%d scenarios written\n", entityNum);
        return 0;
    }
    catch (const std::exception &error)
    {
        printf("FAIL %s\n", error.what());
        return 1;
    }
}

} // namespace qos

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        printf("suqos_ikcheck <game folder> <output file> [seed]\n");
        return 2;
    }
    qos::s_ikGameFolder = argv[1];
    return qos::RunIKCheck(argv[2], argc > 3 ? (uint32_t)atoi(argv[3]) : 1);
}
