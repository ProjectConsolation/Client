// The life of the client game. cgame_mp/cg_main_mp.cpp of the original.

#include "cg_local.h"
#include "cg_math.h"

#include "game/g_public.h"
#include "cg_text.h"

#include "bgame/bg_local.h"
#include "database/zone/zone_registry.h"
#include "sound/snd_public.h"
#include "xanim/dobj_management.h"

#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

// "LOADING... <what>" in the console. cg.isLoading stops CG_DrawActiveFrame.
void CG_LoadingString(const char *text)
{
    cg.isLoading = text[0] != 0;
    if (text[0])
        CG_Printf(CON_CHANNEL_CLIENT, "LOADING... %s\n", text);
}

const snd_alias_list_t *CG_FindSound(const char *name)
{
    if (!name || !name[0] || DB_IsXAssetDefault(ASSET_TYPE_SOUND, name))
        return nullptr;
    return DB_FindXAsset<snd_alias_list_t>(ASSET_TYPE_SOUND, name);
}

// ---- sounds ----

// One sound for each surface, and the default one where there is none. jb_mp_s: 0x102BCBD0
static void CG_RegisterSurfaceTypeSounds(const char *prefix, const snd_alias_list_t **sounds)
{
    const snd_alias_list_t *defaultSound = CG_FindSound(CG_va("%s_default", prefix));
    for (int32_t i = 0; i < CG_SURFACE_SOUNDS; ++i)
    {
        sounds[i] = CG_FindSound(CG_va("%s_%s", prefix, cgi.getSurfaceTypeName(i)));
        if (!sounds[i])
            sounds[i] = defaultSound;
    }
}

// jb_mp_s: 0x102BD6D0
void CG_RegisterSounds()
{
    cgSounds_t &s = cgSounds;
    s = {};
    s.landDmgSound = CG_FindSound("land_damage");
    CG_RegisterSurfaceTypeSounds("grenade_explode", s.grenadeExplodeSound);
    CG_RegisterSurfaceTypeSounds("rocket_explode", s.rocketExplodeSound);
    CG_RegisterSurfaceTypeSounds("bullet_small", s.bulletHitSmallSound);
    CG_RegisterSurfaceTypeSounds("bullet_large", s.bulletHitLargeSound);
    CG_RegisterSurfaceTypeSounds("bullet_ap", s.bulletHitAPSound);
    CG_RegisterSurfaceTypeSounds("bulletspray_small", s.shotgunHitSound);
    CG_RegisterSurfaceTypeSounds("bullet_small_exit", s.bulletExitSmallSound);
    CG_RegisterSurfaceTypeSounds("bullet_large_exit", s.bulletExitLargeSound);
    CG_RegisterSurfaceTypeSounds("bullet_ap_exit", s.bulletExitAPSound);
    CG_RegisterSurfaceTypeSounds("bulletspray_small_exit", s.shotgunExitSound);
    CG_RegisterSurfaceTypeSounds("step_sprint", s.stepSprintSound);
    CG_RegisterSurfaceTypeSounds("step_sprint_plr", s.stepSprintSoundPlayer);
    CG_RegisterSurfaceTypeSounds("step_run", s.stepRunSound);
    CG_RegisterSurfaceTypeSounds("step_run_plr", s.stepRunSoundPlayer);
    CG_RegisterSurfaceTypeSounds("step_walk", s.stepWalkSound);
    CG_RegisterSurfaceTypeSounds("step_walk_plr", s.stepWalkSoundPlayer);
    CG_RegisterSurfaceTypeSounds("step_prone", s.stepProneSound);
    CG_RegisterSurfaceTypeSounds("step_prone_plr", s.stepProneSoundPlayer);
    CG_RegisterSurfaceTypeSounds("step_ladder", s.stepLadderSound);
    CG_RegisterSurfaceTypeSounds("step_ladder_plr", s.stepLadderSoundPlayer);
    CG_RegisterSurfaceTypeSounds("land", s.landSound);
    CG_RegisterSurfaceTypeSounds("land_plr", s.landSoundPlayer);
    s.sprintingEquipmentSound = CG_FindSound("gear_rattle_sprint");
    s.sprintingEquipmentSoundPlayer = CG_FindSound("gear_rattle_plr_sprint");
    s.runningEquipmentSound = CG_FindSound("gear_rattle_run");
    s.runningEquipmentSoundPlayer = CG_FindSound("gear_rattle_plr_run");
    s.walkingEquipmentSound = CG_FindSound("gear_rattle_walk");
    s.walkingEquipmentSoundPlayer = CG_FindSound("gear_rattle_plr_walk");
    s.playerSprintGasp = CG_FindSound("sprint_gasp");
    s.foliageMovement = CG_FindSound("movement_foliage");
    s.bulletWhizby = CG_FindSound("whizby");
    s.meleeSwingLarge = CG_FindSound("melee_swing_large");
    s.meleeSwingSmall = CG_FindSound("melee_swing_small");
    s.meleeHit = CG_FindSound("melee_hit");
    s.meleeHitOther = CG_FindSound("melee_hit_other");
    s.nightVisionOn = CG_FindSound("item_nightvision_on");
    s.nightVisionOff = CG_FindSound("item_nightvision_off");
    s.playerPain = CG_FindSound("player_pain");
    s.playerHeartBeatSound = CG_FindSound("weap_sniper_heartbeat");
    s.playerBreathInSound = CG_FindSound("weap_sniper_breathin");
    s.playerBreathOutSound = CG_FindSound("weap_sniper_breathout");
    s.playerBreathGaspSound = CG_FindSound("weap_sniper_breathgasp");
    s.scopeZoomIn = CG_FindSound("wpn_scope_zoom_in");
    s.scopeZoomOut = CG_FindSound("wpn_scope_zoom_out");
    s.dashBlink = CG_FindSound("ui_dash_blink");
    s.playerSwapOffhand = CG_FindSound("weap_offhand_select");
    s.tryUseDoorBashable = CG_FindSound("try_use_door_bashable");
    s.hitDoorBashable = CG_FindSound("hit_door_bashable");
    s.smashDoorBashable = CG_FindSound("smash_door_bashable");
}

// ---- graphics ----

// The materials that CG_Init itself looks up. jb_mp_s: 0x102C2180
static void CG_RegisterFirstGraphics()
{
    cgMedia_t &m = cgMedia;
    m = {};
    m.whiteMaterial = CG_RegisterMaterial("white");
    m.smallDevFont = DB_FindXAsset<Font_s>(ASSET_TYPE_FONT, "fonts/smallDevFont");
    m.bigDevFont = DB_FindXAsset<Font_s>(ASSET_TYPE_FONT, "fonts/bigDevFont");
    CG_RegisterMaterial("net_disconnect");
    m.ammoCounterBullet = CG_RegisterMaterial("ammo_counter_bullet");
    m.ammoCounterBeltBullet = CG_RegisterMaterial("ammo_counter_beltbullet");
    m.ammoCounterRifleBullet = CG_RegisterMaterial("ammo_counter_riflebullet");
    m.ammoCounterRocket = CG_RegisterMaterial("ammo_counter_rocket");
    m.ammoCounterShotgunShell = CG_RegisterMaterial("ammo_counter_shotgunshell");
    m.reticleCenterDot = CG_RegisterMaterial("reticle_center_dot");
    m.reticleCenterDash = CG_RegisterMaterial("reticle_center_dash");
    m.reticleCenterFriendly = CG_RegisterMaterial("reticle_center_friendly");
    m.reticleCircle = CG_RegisterMaterial("reticle_circle");
    m.reticleBlindFire = CG_RegisterMaterial("reticle_blind_fire");
    m.darknessIcon = CG_RegisterMaterial("darkness_icon");
    for (const char *name : { "killicondied", "killiconcrush", "killiconfalling", "killiconsuicide", "killiconheadshot",
             "killiconmelee" })
    {
        CG_RegisterMaterial(name);
    }
}

// jb_mp_s: 0x102C1A60
void CG_RegisterGraphics(int32_t localClientNum)
{
    cgMedia_t &m = cgMedia;
    CG_LoadingString(" - textures");
    m.lagometerMaterial = CG_RegisterMaterial("lagometer");
    m.connectionMaterial = CG_RegisterMaterial("headicondisconnected");
    m.youInKillCamMaterial = CG_RegisterMaterial("headiconyouinkillcam");
    m.rivalMaterial = CG_RegisterMaterial("headicon_rival");
    m.tracerMaterial = CG_RegisterMaterial("gfx_tracer");
    m.laserMaterial = CG_RegisterMaterial("gfx_laser");
    m.laserLightMaterial = CG_RegisterMaterial("gfx_laser_light");
    // By cursor hint, from 0x113FACC4 on.
    static const struct
    {
        int32_t hint;
        const char *name;
    } hints[] = { { 1, "hint_usable" }, { 3, "hint_quick_kill_1" }, { 4, "hint_quick_kill_2" }, { 8, "hint_download" },
        { 9, "hint_download" }, { 10, "hint_hack" }, { 11, "hint_hack" }, { 12, "hint_open_door" },
        { 13, "hint_movebody" }, { 18, "hint_corner" }, { 19, "hint_cornerleft" }, { 20, "hint_dash_cover" },
        { 21, "hint_coplanar" }, { 22, "hint_climb" } };
    for (const auto &hint : hints)
        m.hintMaterials[hint.hint] = CG_RegisterMaterial(hint.name);
    static const char *const stances[8] = { "stance_stand", "stance_stand_mi6", "stance_stand_org", "stance_crouch",
        "stance_crouch_mi6", "stance_crouch_org", "stance_prone", "stance_flash" };
    for (int32_t i = 0; i < 8; ++i)
        m.stanceMaterials[i] = CG_RegisterMaterial(stances[i]);
    m.objectiveMaterials[0] = CG_RegisterMaterial("objective");
    m.objectiveMaterials[1] = CG_RegisterMaterial("objective_up");
    m.objectiveMaterials[2] = CG_RegisterMaterial("objective_down");
    m.friendMaterials[0] = CG_RegisterMaterial("compassping_friendly");
    m.friendMaterials[1] = CG_RegisterMaterial("objective_friendly_chat");
    static const char *const damage[5] = { "hit_direction", "hit_direction2", "hit_direction3", "hit_direction4",
        "hit_direction5" };
    for (int32_t i = 0; i < 5; ++i)
        m.damageMaterial[i] = CG_RegisterMaterial(damage[i]);
    m.mantleHint = CG_RegisterMaterial("hint_mantle");
    m.climbHint = CG_RegisterMaterial("hint_climb");
    m.compassping_enemy_y = CG_RegisterMaterial("compassping_enemy_y");
    m.compassping_friendlyyelling = CG_RegisterMaterial("compassping_friendlyyelling");
    m.compassping_enemy = CG_RegisterMaterial("compassping_enemy_r");
    m.compassping_enemyfiring = CG_RegisterMaterial("compassping_enemy_r_firing");
    m.compassping_enemyyelling = CG_RegisterMaterial("compassping_enemy_r_talk");
    m.compassping_rival = CG_RegisterMaterial("compassping_rival");
    m.compassping_grenade = CG_RegisterMaterial("compassping_grenade");
    m.compassping_explosion = CG_RegisterMaterial("compassping_explosion");
    m.mp_bond_map = CG_RegisterMaterial("mp_bond_map");
    m.compass_radarline = CG_RegisterMaterial("compass_radarline");
    m.compassping_awareness = CG_RegisterMaterial("compassping_awareness");
    m.compass_helicopter_enemy = CG_RegisterMaterial("compass_objpoint_helicopter_busy");
    m.compass_helicopter_friendly = CG_RegisterMaterial("compass_objpoint_helicopter_friendly");
    m.compass_plane_enemy = CG_RegisterMaterial("compass_objpoint_airstrike_busy");
    m.compass_plane_friendly = CG_RegisterMaterial("compass_objpoint_airstrike_friendly");
    m.grenadeIconFrag = CG_RegisterMaterial("hud_grenadeicon");
    m.grenadeIconFlash = CG_RegisterMaterial("hud_flashbangicon");
    m.proxIcon = CG_RegisterMaterial("hud_proxicon");
    m.grenadeIconThrowBack = CG_RegisterMaterial("hud_grenadethrowback");
    m.proxReclaim = CG_RegisterMaterial("hud_proxreclaim");
    m.grenadePointer = CG_RegisterMaterial("hud_grenadepointer");
    m.teamStatusBar = CG_RegisterMaterial("hudcolorbar");
    m.spreadDebugCircle = CG_RegisterMaterial("spread_debug_circle");
    CG_LoadingString(" - models");
    m.balloonMaterial = CG_RegisterMaterial("headicontalkballoon");
    for (const char *name : { "black", "hudscoreboardscroll_uparrow", "hudscoreboardscroll_upkey",
             "hudscoreboardscroll_downarrow", "hudscoreboardscroll_downkey" })
    {
        CG_RegisterMaterial(name); // CG_RegisterScoreboardGraphics, 0x102A4DF0
    }
    CG_LoadingString(" - items");
    CG_RegisterItems(localClientNum);
    CG_LoadingString(" - inline models");
    CG_LoadingString(" - server models");
    // Number 0 of both is "none", and the lists have no holes.
    for (int32_t i = 1; i < MAX_GAME_MODELS && CG_ConfigString(CS_MODELS + i)[0]; ++i)
        cgs.gameModels[i] = cgi.registerModel(CG_ConfigString(CS_MODELS + i));
    for (int32_t i = 1; i < MAX_GAME_EFFECTS && CG_ConfigString(CS_EFFECT_NAMES + i)[0]; ++i)
        cgs.fxs[i] = cgi.registerEffect(CG_ConfigString(CS_EFFECT_NAMES + i));
    cgs.smokeGrenadeFx = cgi.registerEffect("props/american_smoke_grenade_mp");
    for (int32_t i = 1; i < CG_MAX_SHOCKS; ++i)
    {
        const char *name = CG_ConfigString(CS_SHELLSHOCKS + i);
        if (!name[0])
            break;
        if (!CG_LoadShellShock(name, &cg_shellshockParms[i]))
            CG_Error("couldn't register shell shock '%s' -- see console\n", name);
    }
    if (!CG_LoadShellShock("hold_breath", &cgs.holdBreathParams))
        CG_Error("Couldn't find shock file [hold_breath.shock]\n");
    m.fx = DB_FindXAsset<FxImpactTable>(ASSET_TYPE_IMPACT_FX, "");
    if (!m.fx || !m.fx->table)
        CG_Error("Error reading CSV files in the fx directory to identify impact effects");
    m.fxNoBloodFleshHit = cgi.registerEffect("impacts/flesh_hit_noblood");
    m.fxVehicleTireDust = cgi.registerEffect("dust/dust_vehicle_tires");
    for (int32_t i = 0; i < MAX_CUSTOM_EFFECTS; ++i)
    {
        const char *name = CG_ConfigString(CS_CUSTOM_IMPACTS + i);
        m.customEffects[i] = name[0] ? cgi.registerEffect(name) : nullptr;
        m.customEffectTimes[i] = 0;
    }
    CG_LoadingString(" - game media done");
}

// ---- the state of the shared game code ----

static XModel *CG_BgGetXModel(const char *name)
{
    return cgi.registerModel(name);
}

// The weapon in the hand and its parts, then the DObj. jb_mp_s: 0x102BE6A0
static void CG_CreatePlayerDObj(DObjModel_s *models, int32_t numModels, XAnimTree_s *tree, int32_t entNum,
    int32_t localClientNum, clientInfo_t *ci)
{
    if (ci->iDObjWeapon && !ci->hideWeapon && numModels < DOBJ_MAX_SUBMODELS)
    {
        const WeaponDef *weapDef = cgi.getWeaponDef(ci->iDObjWeapon);
        if (weapDef->worldModel)
        {
            const char *bone = ci->leftHandGun ? cgv.cg_weaponleftbone.string : cgv.cg_weaponrightbone.string;
            models[numModels++] = { weapDef->worldModel, (uint16_t)cgi.internString(bone), false };
            numModels = CG_AddWeaponAttachments(models, numModels, weapDef);
        }
    }
    Com_ClientDObjCreate(models, (uint32_t)numModels, tree, entNum, localClientNum, entNum == cg.clientNum);
    CG_ForgetCullOrigin(entNum);
}

static DObj_s *CG_BgGetDObj(int32_t entNum, int32_t localClientNum)
{
    return Com_GetClientDObj(entNum, localClientNum);
}

static void CG_BgSafeDObjFree(int32_t entNum, int32_t localClientNum)
{
    Com_SafeClientDObjFree(entNum, localClientNum);
}

// jb_mp_s: 0x102BC6C0
static bool CG_BgIsInFirstPerson(int32_t localClientNum, int32_t clientNum)
{
    return CG_IsPlayerFollowed() && clientNum == cg.nextSnap->ps.clientNum;
}

static entityState_t *CG_BgGetEntityState(int32_t localClientNum, int32_t entNum)
{
    return &cg_entities[entNum].nextState;
}

// jb_mp_s: 0x101133D0
static bool CG_BgGetEntityOriginAngles(int32_t localClientNum, int32_t entNum, float *origin, float *angles)
{
    Vec3Copy(cg_entities[entNum].pose.origin, origin);
    Vec3Copy(cg_entities[entNum].pose.angles, angles);
    return true;
}

static int32_t CG_BgGetLocalClientNum(const pmove_t *pm)
{
    return cg.localClientNum;
}

// jb_mp_s: 0x102BDD10
static void CG_BgPlayAnimScriptSound(int32_t clientNum, int32_t soundAlias)
{
    if (const snd_alias_list_t *list = cg_animScriptSounds.Get(soundAlias))
        cgi.playSound(cg.nextSnap->ps.clientNum, cg.nextSnap->ps.origin, list);
}

static void CG_BgPlaySound(int32_t localClientNum, int32_t entNum, const float *origin, const char *alias)
{
    cgi.playSoundByName(entNum, origin, alias);
}

// Where a bone of an entity is. jb_mp_s: 0x102B9230, 0x102B9140
static bool CG_BgGetTagAxis(int32_t localClientNum, int32_t entNum, uint32_t tagName, bool world,
    float (*axisAndOrigin)[3])
{
    DObj_s *obj = Com_GetClientDObj(entNum, localClientNum);
    const centity_t *cent = CG_BgIsInFirstPerson(localClientNum, entNum) ? &cg.predictedPlayerEntity
                                                                         : &cg_entities[entNum];
    if (!obj || !CG_DObjGetWorldTagMatrix(&cent->pose, obj, tagName, axisAndOrigin, axisAndOrigin[3]))
        return false;
    if (!world)
        Vec3Sub(axisAndOrigin[3], cg.refdef.viewOffset, axisAndOrigin[3]); // as the bones are
    return true;
}

// SUQOS: the tables that the DLL fills in CG_Init. The members that are not here stay null: getTagMat,
// unknown_160532 and notify have no function in the client game yet. cg_connect.cpp sets findEntityByTargetname.
static void CG_SetupBgs()
{
    bgs_t &b = cg.bgs;
    b.anim_user = 0; // the server has 1
    b.isServer = false;
    b.animScriptData.soundAlias = [](const char *name) { return cg_animScriptSounds.Add(name); };
    b.animScriptData.playSoundAlias = CG_BgPlayAnimScriptSound;
    b.getXModel = CG_BgGetXModel;
    b.createDObj = CG_CreatePlayerDObj;
    b.getDObj = CG_BgGetDObj;
    b.safeDObjFree = CG_BgSafeDObjFree;
    b.allocXAnim = cgi.allocAnimTree;
    b.isInFirstPerson = CG_BgIsInFirstPerson;
    b.getEntityState = CG_BgGetEntityState;
    b.getEntityOriginAngles = CG_BgGetEntityOriginAngles;
    b.getTagAxis = CG_BgGetTagAxis;
    b.getLocalClientNum = CG_BgGetLocalClientNum;
    b.playSound = CG_BgPlaySound;
}

CgAnimScriptSounds cg_animScriptSounds;

int32_t CgAnimScriptSounds::Add(const char *name)
{
    if (count >= 255)
        return 0;
    lists[count++] = CG_FindSound(name);
    return count;
}

const snd_alias_list_t *CgAnimScriptSounds::Get(int32_t number) const
{
    return number >= 1 && number <= count ? lists[number - 1] : nullptr;
}

// jb_mp_s: 0x102BD1E0
void CG_CreateAnimTrees()
{
    XAnim_s *anims = cg.bgs.generic_human.anims;
    for (clientInfo_t &ci : cg.bgs.clientinfo)
        ci.pXAnimTree = XAnimCreateTree(anims, cgi.allocAnimTree);
    for (clientInfo_t &ci : cg.bgs.clientinfo)
        ci.pXAnimTreeShadow = XAnimCreateTree(anims, cgi.allocAnimTree);
    for (clientInfo_t &ci : cgs.corpseinfo)
        ci.pXAnimTree = XAnimCreateTree(anims, cgi.allocAnimTree);
}

// jb_mp_s: 0x102BDDD0
void CG_FreeAnimTrees()
{
    auto freeTree = [](XAnimTree_s *&tree) {
        if (tree)
            XAnimFreeTree(tree, cgi.freeAnimTree);
        tree = nullptr;
    };
    for (clientInfo_t &ci : cg.bgs.clientinfo)
    {
        freeTree(ci.pXAnimTree);
        freeTree(ci.pXAnimTreeShadow);
    }
    for (clientInfo_t &ci : cgs.corpseinfo)
        freeTree(ci.pXAnimTree);
}

// ---- start and end ----

// Before CG_Init the engine must have: the imports set, CM_LoadMap done, the weapons and the map's zone loaded.
// jb_mp_s: 0x102C2180
void CG_Init(int32_t localClientNum, int32_t serverMessageNum, int32_t serverCommandSequence, int32_t clientNum)
{
    std::memset((void *)&cg, 0, sizeof(cg)); // too big for a temporary
    std::memset((void *)&cgs, 0, sizeof(cgs));
    std::memset((void *)cg_entities, 0, sizeof(cg_entities));
    std::memset(cg_weaponsArray, 0, sizeof(cg_weaponsArray));
    cg_animScriptSounds.Clear();
    CG_ClearCameraShakes();
    CG_ClearCompassPingData();
    CG_ClearBlur();
    CG_InitCustomCameras();
    CG_InitWaterEffects();
    CG_InitConsoleCommands();
    cg.localClientNum = localClientNum;
    cg.clientNum = clientNum;
    cg.viewModelPose.eType = ET_EVENTS;
    cg.viewModelPose.localClientNum = (uint8_t)localClientNum;
    cgi.resetStance();
    cgi.resetAds();
    CG_SetupBgs();
    const CgBgsScope bgsScope;
    cg.drawHud = 1;
    cg.lastHealthPulseReset = 1;
    cgs.processedSnapshotNum = serverMessageNum;
    cgs.serverCommandSequence = serverCommandSequence;
    cgs.localServer = cgi.isLocalServer();
    CG_ParseServerInfo();
    CG_SetDvarsFromConfigStrings();
    cgi.loadHudMenus(localClientNum);
    CG_RegisterFirstGraphics();
    cgs.viewX = 0;
    cgs.viewY = 0;
    cgi.getDisplay(&cgs.viewWidth, &cgs.viewHeight, &cgs.viewAspect);
    if (std::strcmp(CG_ConfigString(CS_GAME_VERSION), "cod"))
        CG_Error("Client/Server game mismatch: %s/%s", "cod", CG_ConfigString(CS_GAME_VERSION));
    cgs.unknown_298 = CG_ConfigStringInt(CS_REDCROSSHAIRS);
    CG_SetupWeaponDef();
    cgi.createPlayerAnims();
    CG_CreateAnimTrees();
    GScr_LoadConsts();

    CG_LoadingString("collision map");
    cgi.loadCollision(cgs.mapname);
    cg.cursorHintIcon = 0;
    CG_LoadingString("graphics");
    CG_ParsePlayerInfos();
    CG_LoadingString(cgs.mapname);
    cgi.loadWorld(cgs.mapname);
    CG_LoadingString("game media");
    cgi.initEffects(localClientNum);
    CG_RegisterGraphics(localClientNum);
    CG_LoadingString("sounds");
    CG_RegisterSounds();
    CG_LoadingString("clients");
    float compassX;
    cgi.getHudMenuRect("Compass", &compassX, &cgs.compassY, &cgs.compassWidth, &cgs.compassHeight);
    for (centity_t &cent : cg_entities)
        cent.pose.localClientNum = (uint8_t)localClientNum;
    cg.predictedPlayerEntity.pose.localClientNum = (uint8_t)localClientNum;
    CG_InitLocalEntities();
    cgi.initDynamicEntities(localClientNum);
    CG_LoadingString("");
    CG_SetConfigValues();
    CG_SetNorthYaw();
    cgi.stopSounds(SND_STOP_ALL);
    CG_ParseFog();
    cgi.initLights();
    cgi.initAimAssist(localClientNum);
    CG_ParseVote();
}

// jb_mp_s: 0x102C1800
void CG_Shutdown(int32_t localClientNum)
{
    const CgBgsScope bgsScope;
    cgi.resetSoundFade();
    CG_SetNextSnap(localClientNum, nullptr);
    CG_FreeWeapons(localClientNum);
    for (int32_t i = 0; i < MAX_GENTITIES; ++i)
        CG_SafeDObjFree(i);
    CG_FreeAnimTrees();
    cgi.initEffects(localClientNum); // empty again
    std::memset((void *)&cg, 0, sizeof(cg));
    CG_ClearCameraShakes();
    CG_ClearCompassPingData();
}

} // namespace qos
