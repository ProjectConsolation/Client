#include "cg_connect.h"

#include <aim_assist/aim_assist.h>
#include <gfx_d3d/r_state.h>
#include <DynEntity/dynentity.h>
#include <DynEntity/dynentity_connect.h>
#include <EffectsCore/fx_beam.h>
#include <EffectsCore/fx_draw.h>
#include <bgame/bg_bullet.h>
#include <bgame/bg_math.h>
#include <client/cl_console.h>
#include <EffectsCore/fx_marks.h>
#include <EffectsCore/fx_sprite.h>
#include <EffectsCore/fx_system.h>
#include <bgame/bg_cover.h>
#include <bgame/bg_dvars.h>
#include <bgame/bg_playertypes.h>
#include <bgame/bg_weapons.h>
#include <cgame/cg_local.h>
#include <client/cl_keys.h>
#include <client/cl_leaderboards.h>
#include <client/cl_message.h>
#include <client/cl_public.h>
#include <client/cl_scrn.h>
#include <database/zone/zone_registry.h>
#include <game/g_public.h>
#include <gfx_d3d/r_gfx.h>
#include <gfx_d3d/r_host.h>
#include <gfx_d3d/r_init.h>
#include <gfx_d3d/r_rendercmds.h>
#include <gfx_d3d/scene/r_scene.h>
#include <ik/ik.h>
#include <physics/phys_main.h>
#include <physics/ragdoll.h>
#include <game/g_public.h>
#include <qcommon/cm_public.h>
#include <qcommon/cm_world.h>
#include <qcommon/com_base.h>
#include <qcommon/live_storage.h>
#include <qcommon/graph.h>
#include <qcommon/msg_netfields.h>
#include <script/scr_stringlist.h>
#include <server/sv_public.h>
#include <sound/snd_public.h>
#include <stringed/stringed_hooks.h>
#include <ui/screen_placement.h>
#include <ui/ui_local.h>
#include <ui/ui_public.h>
#include <xanim/dobj_management.h>
#include <xanim/xanim.h>
#include <xanim/xanim_math.h>

#include <algorithm>
#include <cfloat>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

// ---- parts that nobody has written yet ----

// Such an import says so once and then does nothing.
template <int Line, typename R, typename... Args>
static void SetNotWritten(R (*&slot)(Args...), const char *name)
{
    static const char *s_name;
    s_name = name;
    slot = [](Args...) -> R {
        static bool s_isReported;
        if (!s_isReported)
            base::PrintError(0, "client game: %s is not written yet\n", s_name);
        s_isReported = true;
        if constexpr (std::is_same_v<R, const char *>)
            return "";
        else if constexpr (!std::is_void_v<R>)
            return R();
    };
}
#define NOT_WRITTEN(member) SetNotWritten<__LINE__>(import.member, #member)

// ---- dvars ----

struct CgDvarLink
{
    CgDvar *dvar;
    dvar_s *engine;
    std::string text;
};
static std::vector<std::unique_ptr<CgDvarLink>> s_dvars;

static void ReadDvar(CgDvarLink &link)
{
    base::DvarValue value;
    base::Dvar_Read(link.engine, &value);
    switch (link.dvar->type)
    {
    case CG_DVAR_TYPE_BOOL: link.dvar->enabled = value.enabled; break;
    case CG_DVAR_TYPE_INT:
    case CG_DVAR_TYPE_ENUM: link.dvar->integer = value.integer; break;
    case CG_DVAR_TYPE_FLOAT: link.dvar->value = value.vector[0]; break;
    case CG_DVAR_TYPE_VEC:
    case CG_DVAR_TYPE_COLOR: memcpy(link.dvar->vector, value.vector, sizeof(link.dvar->vector)); break;
    case CG_DVAR_TYPE_STRING:
        link.text = value.string ? value.string : "";
        link.dvar->string = link.text.c_str();
        break;
    }
}

// SUQOS: DEVIATION - how much of the screen the hud uses, from the Client mod. 1, all of it, is the stock game.
struct SafeAreaDvar
{
    const char *name;
    const char *description;
    dvar_s *dvar;

    float Value() const { return *(const float *)base::Dvar_Current(dvar); }
};
static SafeAreaDvar s_safeArea[2] = {
    { "safeArea_horizontal", "Horizontal safe-area fraction for HUD placement.", nullptr },
    { "safeArea_vertical", "Vertical safe-area fraction for HUD placement.", nullptr },
};

static void RegisterSafeAreaDvars()
{
    for (SafeAreaDvar &area : s_safeArea)
    {
        base::DvarDef def;
        def.name = area.name;
        def.type = base::DvarType::Float;
        def.reset.vector[0] = 1.0f;
        def.floatMax = 1.0f;
        def.flags = 1; // saved in the config
        def.description = area.description;
        area.dvar = base::Dvar_Register(def);
    }
}

static void RegisterCgDvar(CgDvar *dvar)
{
    dvar_s *engine = base::Dvar_Find(dvar->name);
    if (dvar->owned || !engine)
    {
        // A dvar of another system that does not exist yet: that system would register it with the same values.
        base::DvarDef def;
        def.name = dvar->name;
        def.flags = dvar->flags;
        def.configFlags = dvar->flags2;
        def.description = dvar->description ? dvar->description : "";
        def.intMin = dvar->intMin;
        def.intMax = dvar->intMax;
        def.floatMin = dvar->floatMin;
        def.floatMax = dvar->floatMax;
        switch (dvar->type)
        {
        case CG_DVAR_TYPE_BOOL: def.type = base::DvarType::Bool; def.reset.enabled = dvar->enabled; break;
        case CG_DVAR_TYPE_INT: def.type = base::DvarType::Int; def.reset.integer = dvar->integer; break;
        case CG_DVAR_TYPE_FLOAT: def.type = base::DvarType::Float; def.reset.vector[0] = dvar->value; break;
        case CG_DVAR_TYPE_VEC: def.type = (base::DvarType)dvar->count; memcpy(def.reset.vector, dvar->vector, sizeof(def.reset.vector)); break;
        case CG_DVAR_TYPE_COLOR: def.type = base::DvarType::Color; memcpy(def.reset.vector, dvar->vector, sizeof(def.reset.vector)); break;
        case CG_DVAR_TYPE_STRING: def.type = base::DvarType::String; def.reset.string = dvar->string ? dvar->string : ""; break;
        case CG_DVAR_TYPE_ENUM:
        {
            // The names stay for as long as the program runs, as the dvar does.
            def.type = base::DvarType::Enum;
            def.reset.integer = dvar->integer;
            std::vector<const char *> *names = new std::vector<const char *>();
            std::string all = dvar->enumNames;
            for (size_t start = 0; start <= all.size();)
            {
                const size_t end = std::min(all.find('|', start), all.size());
                names->push_back(_strdup(all.substr(start, end - start).c_str()));
                start = end + 1;
            }
            names->push_back(nullptr);
            def.enumNames = names->data();
            break;
        }
        }
        engine = base::Dvar_Register(def);
    }
    s_dvars.push_back(std::make_unique<CgDvarLink>(CgDvarLink{ dvar, engine, {} }));
    ReadDvar(*s_dvars.back());
}

// The modified flag belongs to the owner of a dvar, so the values are simply read again.
static void UpdateDvars()
{
    for (const std::unique_ptr<CgDvarLink> &link : s_dvars)
        ReadDvar(*link);
}

// ---- the picture ----

static std::vector<GfxLight> s_lights;

static void RenderScene(const refdef_t *refdef)
{
    g_viewModelFov = { cgv.cg_vm_fov.value, std::clamp(cg.predictedPlayerState.fWeaponPosFrac, 0.0f, 1.0f) };
    GfxSceneView view;
    R_InitSceneView(&view, refdef->width, refdef->height, 65.0f);
    view.x = refdef->x;
    view.y = refdef->y;
    view.tanHalfFovX = refdef->tanHalfFovX;
    view.tanHalfFovY = refdef->tanHalfFovY;
    memcpy(view.viewOrigin, refdef->vieworg, sizeof(view.viewOrigin));
    memcpy(view.viewAxis, refdef->viewaxis, sizeof(view.viewAxis));
    memcpy(view.viewOffset, refdef->viewOffset, sizeof(view.viewOffset));
    view.time = refdef->time;
    view.zNear = refdef->zNear;
    view.blurRadius = refdef->blurRadius;
    static_assert(sizeof(view.dof) == sizeof(refdef->dof));
    memcpy(&view.dof, &refdef->dof, sizeof(view.dof));
    view.film.enabled = refdef->filmEnabled;
    view.film.colorTemp = refdef->filmColorTemp;
    view.film.hue = refdef->filmHue;
    view.film.saturation = refdef->filmSaturation;
    view.film.contrast = refdef->filmContrast;
    view.film.brightness = refdef->filmBrightness;
    view.film.invert = refdef->filmInvert;
    memcpy(view.film.blackLevel, refdef->filmBlackLevel, sizeof(view.film.blackLevel));
    memcpy(view.film.whiteLevel, refdef->filmWhiteLevel, sizeof(view.film.whiteLevel));
    memcpy(view.film.darkTint, refdef->filmDarkTint, sizeof(view.film.darkTint));
    memcpy(view.film.middleTint, refdef->filmMidTint, sizeof(view.film.middleTint));
    memcpy(view.film.lightTint, refdef->filmLightTint, sizeof(view.film.lightTint));
    memcpy(view.film.tintRange, refdef->filmTintDLRange, sizeof(view.film.tintRange));
    view.glow.enabled = refdef->glowEnabled;
    view.glow.bloomCutoff = refdef->glowBloomCutoff;
    view.glow.bloomDesaturation = refdef->glowBloomDesaturation;
    view.glow.bloomIntensity = refdef->glowBloomIntensity0;
    view.glow.radius = refdef->glowRadius0;
    view.glow2.enabled = refdef->glow2Enabled;
    view.glow2.bloomCutoff = refdef->glow2BloomCutoff;
    view.glow2.bloomDesaturation = refdef->glow2BloomDesaturation;
    view.glow2.bloomIntensity = refdef->glow2BloomIntensity;
    view.glow2.radius = refdef->glow2Radius;
    view.glow2.rayExpansion = refdef->rayExpansion;
    view.glow2.rayIntensity = refdef->rayIntensity;
    view.glow2.unknown_1C = refdef->rayFalloff;
    memcpy(view.glow2.godraysTint, refdef->godraysColorTint, sizeof(refdef->godraysColorTint));
    view.revive = { refdef->reviveEnabled, refdef->reviveHighlightRange[0], refdef->reviveHighlightRange[1] };
    memcpy(view.revive.darkTintCenter, refdef->reviveDarkTintCenter, sizeof(view.revive.darkTintCenter));
    memcpy(view.revive.lightTintCenter, refdef->reviveLightTintCenter, sizeof(view.revive.lightTintCenter));
    view.revive.desaturationCenter = refdef->reviveDesaturationCenter;
    view.revive.contrastEdge = refdef->reviveContrastEdge;
    view.revive.brightnessEdge = refdef->reviveBrightnessEdge;
    memcpy(view.revive.darkTintEdge, refdef->reviveDarkTintEdge, sizeof(view.revive.darkTintEdge));
    memcpy(view.revive.lightTintEdge, refdef->reviveLightTintEdge, sizeof(view.revive.lightTintEdge));
    view.revive.desaturationEdge = refdef->reviveDesaturationEdge;
    view.revive.blurRadiusEdge = refdef->reviveBlurRadiusEdge;
    view.revive.highThreshold = refdef->reviveHighThreshold;
    view.revive.lowThreshold = refdef->reviveLowThreshold;
    view.motionBlur.isAllowed = cgv.r_blur_extra.enabled;
    view.motionBlur.isFalling = bg_fallMotionBlur.active;
    memcpy(view.motionBlur.fallMotionVector, bg_fallMotionBlur.vector, sizeof(view.motionBlur.fallMotionVector));
    view.motionBlur.isDashingToCover = cover_motionBlur;
    view.localClientNum = refdef->localClientNum;
    view.lights = s_lights.empty() ? nullptr : s_lights.data();
    R_RenderScene(&view);
    CL_UpdateSound(); // the DLL has it inside R_GenerateSortedDrawSurfs
}

DObjAnimMat *CG_CalcScenePose(void *pose, DObj_s *obj, uint32_t *partBits)
{
    CG_DObjCalcPose((const cpose_t *)pose, obj, partBits);
    return obj->skel.mat;
}

static void AddDObjToScene(DObj_s *obj, const cpose_t *pose, int32_t entnum, uint32_t renderFlags, const float *lightingOrigin,
    float materialTime)
{
    GfxScenePose scenePose;
    scenePose.pose = (void *)pose;
    scenePose.lightingHandle = const_cast<uint16_t *>(&pose->lightingHandle);
    memcpy(scenePose.origin, pose->origin, sizeof(scenePose.origin));
    memcpy(scenePose.angles, pose->angles, sizeof(scenePose.angles));
    // An object with a time of its own counts from there: the event that starts its materials. (In 0x103C7620)
    if (obj->materialTime)
        materialTime = (float)((uint32_t)base::Milliseconds() - obj->materialTime) * 0.001f;
    R_AddDObjToScene(obj, &scenePose, (uint32_t)entnum, renderFlags, lightingOrigin, materialTime);
}

// A light that others are lit by can turn and move only as far as the map was compiled for. The middle of 0x102B6A10.
static void LimitPrimaryLight(const ComPrimaryLight &inMap, const CgPrimaryLight &from, GfxLight *to)
{
    if (inMap.rotationLimit < 1.0f)
    {
        memcpy(to->dir, from.dir, sizeof(to->dir));
        const float cosAngle = bg_math::Vec3Dot(from.dir, inMap.dir);
        if (cosAngle < inMap.rotationLimit)
        {
            const float scale = sqrtf((1.0f - inMap.rotationLimit * inMap.rotationLimit) / (1.0f - cosAngle * cosAngle));
            for (int32_t i = 0; i < 3; ++i)
                to->dir[i] = (from.dir[i] - cosAngle * inMap.dir[i]) * scale + inMap.dir[i] * inMap.rotationLimit;
        }
    }
    if (inMap.translationLimit > 0.0f)
    {
        memcpy(to->origin, from.origin, sizeof(to->origin));
        const float distSq = bg_math::Vec3DistanceSq(from.origin, inMap.origin);
        if (distSq >= inMap.translationLimit * inMap.translationLimit)
        {
            const float scale = inMap.translationLimit / sqrtf(distSq);
            for (int32_t i = 0; i < 3; ++i)
                to->origin[i] = (from.origin[i] - inMap.origin[i]) * scale + inMap.origin[i];
        }
    }
}

// jb_mp_s: 0x102B6A10
static void SetPrimaryLight(int32_t index, const CgPrimaryLight &light)
{
    if (index < 0 || index >= (int32_t)s_lights.size())
        return;
    GfxLight &to = s_lights[index];
    memcpy(to.color, light.color, sizeof(to.color));
    bool isPrimary = false;
    const ComPrimaryLight *inMap = R_GetMapLight(index, &isPrimary);
    if (!isPrimary)
    {
        memcpy(to.dir, light.dir, sizeof(to.dir));
        memcpy(to.origin, light.origin, sizeof(to.origin));
    }
    else
    {
        LimitPrimaryLight(*inMap, light, &to);
    }
    to.radius = light.radius;
    to.cosHalfFovOuter = light.cosHalfFovOuter;
    to.cosHalfFovInner = light.cosHalfFovInner;
    to.unknown_06 = (uint16_t)light.exponent;
}

// jb_mp_s: 0x10442540
static void InitLights()
{
    int32_t count = 0;
    const GfxLight *lights = R_GetWorldLights(&count);
    s_lights.assign(lights, lights + count);
}

void CG_GetEffectLighting(const float *origin, float *rgb)
{
    R_GetEffectLightingAtPoint(origin, s_lights.data(), (int32_t)s_lights.size(), rgb);
}

static void LoadWorld(const char *name)
{
    int32_t checksum = 0;
    R_SyncRenderThread();
    R_LoadWorld(name, &checksum);
    InitLights();
}

static void DrawPic(float x, float y, float w, float h, int32_t horzAlign, int32_t vertAlign, const float *color, Material *material)
{
    ScrPlace_ApplyRect(&scrPlaceView[0], &x, &y, &w, &h, horzAlign, vertAlign);
    R_AddCmdDrawStretchPic(x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, color, material);
}

// ---- collision ----

// ---- skeletons ----

// The bones of all objects of a frame. jb_mp_s: 0x103029E0
static constexpr size_t SKELETON_MEMORY = 0x100000;
static std::vector<uint8_t> s_skeletons;
static size_t s_skeletonsUsed;
static int32_t s_skeletonTime = 1;

static void ClearSkeletons()
{
    if (s_skeletons.empty())
        s_skeletons.resize(SKELETON_MEMORY + 16);
    s_skeletonsUsed = 0;
    ++s_skeletonTime;
    Com_ClientDObjClearAllSkel();
}

// Gives the object bones of this frame, of which none is calculated yet. False when the memory is full.
// jb_mp_s: 0x103029E0
static bool CreateSkeleton(DObj_s *obj)
{
    if (DObjSkelExists(obj, s_skeletonTime))
        return true;
    if (s_skeletons.empty())
        ClearSkeletons();
    DObjClearSkel(obj);
    const size_t size = (DObjGetAllocSkelSize(obj) + 15) & ~(size_t)15;
    if (s_skeletonsUsed + size > SKELETON_MEMORY)
    {
        static int32_t s_warnedTime;
        if (s_warnedTime != s_skeletonTime)
            base::PrintWarning(14, "WARNING: CL_SKEL_MEMORY_SIZE exceeded - not calculating skeleton\n");
        s_warnedTime = s_skeletonTime;
        return false;
    }
    uint8_t *memory = (uint8_t *)(((uintptr_t)s_skeletons.data() + 15) & ~(uintptr_t)15);
    DObjCreateSkel(obj, (DObjAnimMat *)(memory + s_skeletonsUsed), s_skeletonTime);
    s_skeletonsUsed += size;
    return true;
}

// ---- the table ----

static void FillGeneral(cgameImport_t &import)
{
    import.print = [](int32_t channel, const char *text) { base::Print(channel, "%s", text); };
    import.printDeveloper = [](int32_t channel, const char *text) {
        if (base::Dvar_Number("developer"))
            base::Print(channel, "%s", text);
    };
    import.printWarning = [](int32_t channel, const char *text) { base::PrintWarning(channel, "%s", text); };
    import.printError = [](int32_t channel, const char *text) { base::PrintError(channel, "%s", text); };
    import.error = [](const char *text) { throw std::runtime_error(text); };
    import.milliseconds = base::Milliseconds;
    import.registerDvar = RegisterCgDvar;
    import.setDvar = base::Dvar_SetText;
    import.getDvarColor = [](const char *name, float *color) {
        const dvar_s *const dvar = base::Dvar_Find(name);
        if (!dvar || base::Dvar_TypeOf(dvar) != base::DvarType::Color)
            return false;
        base::DvarValue value;
        base::Dvar_Read(dvar, &value);
        memcpy(color, value.vector, sizeof(value.vector));
        return true;
    };
    import.dvarText = base::Dvar_Text;
    import.addCommand = base::Command_Add;
    import.addCommandText = base::Command_AddText;
    import.openQuickMessages = [] {
        if (!Menus_AnyFullScreenVisible(&uiContext))
            UI_SetActiveMenu(0, UIMENU_WM_QUICKMESSAGE);
    };
    import.commandArgCount = base::Command_ArgCount;
    import.commandArg = base::Command_Arg;
    import.isDvarSet = [](const char *name) { return base::Dvar_Number(name) != 0; };
    import.localize = SEH_SafeTranslateString;
    import.localizeMessage = [](const char *text, const char *messageType) -> const char * {
        return SEH_LocalizeTextMessage(text ? text : "", messageType, LOCMSG_SAFE);
    };
    import.findLowercaseString = [](const char *text) { return SL_FindLowercaseString(text); };
    import.internString = [](const char *text) { return (uint32_t)Zone_InternString(text); };
}

// jb_mp_s: 0x102FAFA0
Material *CL_GetRankIcon(int32_t rank, int32_t prestige)
{
    const auto *const table = (const StringTable *)DB_FindXAssetHeader(ASSET_TYPE_STRINGTABLE, "mp/rankIconTable.csv", false);
    const int32_t column = prestige + 1;
    if (!table || column < 0 || column >= table->columnCount)
        return nullptr;
    const std::string number = std::to_string(rank);
    for (int32_t row = 0; row < table->rowCount; ++row)
    {
        const char *const *const cells = &table->values[row * table->columnCount];
        if (!cells[0] || number != cells[0])
            continue;
        const char *const name = cells[column];
        auto *const icon = name && *name ? (Material *)DB_FindXAssetHeader(ASSET_TYPE_MATERIAL, name, false) : nullptr;
        return icon && !CG_LooksLikeDefault(icon) ? icon : nullptr;
    }
    return nullptr;
}

static void FillConnection(cgameImport_t &import)
{
    import.isLocalServer = CL_IsLocalServer;
    import.connectionState = [] { return (int32_t)CL_GetConnectionState(); };
    import.getConfigString = CL_GetConfigString;
    import.getCurrentSnapshotNumber = [](int32_t, int32_t *number, int32_t *serverTime) { CL_GetCurrentSnapshotNumber(number, serverTime); };
    import.getSnapshot = [](int32_t, int32_t number, snapshot_t *snap) {
        if (!CL_GetSnapshot(number, snap))
            return false;
        // Every snapshot switches the body on again: a restart of the map has set cg_thirdPerson to 0. In the DLL that
        // is in CL_ParseSnapshot (0x1030D2A0).
        if (cgv.cg_viewPersBond.enabled)
        {
            if (!CG_GetThirdPersonMode())
                base::Dvar_SetText("cg_thirdPerson", "1");
            if (std::strcmp(cgv.cg_viewModelWeapBone.string, "tag_weapon_right"))
                base::Dvar_SetText("cg_viewModelWeapBone", "tag_weapon_right");
        }
        return true;
    };
    import.beginServerCommand = [](int32_t, int32_t number) { return CL_CGameNeedsServerCommand(number); };
    import.endServerCommand = [] {};
    import.commandArgc = [] { return CL_GetServerCommandArgs().Count(); };
    import.commandArgv = [](int32_t index) { return CL_GetServerCommandArgs()[index]; };
    import.addReliableCommand = [](int32_t, const char *text) { CL_AddReliableCommand(text); };
    import.getCurrentCmdNumber = [](int32_t) { return CL_GetCurrentCmdNumber(); };
    import.getUserCmd = [](int32_t, int32_t number, usercmd_t *cmd) { return CL_GetUserCmd(number, cmd); };
    import.setUserCmdValues = [](const CgUserCmdValues &values) {
        CL_SetUserCmdWeapons((int32_t)values.weapon, values.offHandIndex);
        CL_SetUserCmdAimValues(values.kickAngles);
        CL_SetFOVSensitivityScale(values.sensitivity);
        CL_SetExtraButtons((uint32_t)values.extraButtons);
    };
    import.setPredictedData = [](const float *origin, const float *velocity, int32_t bobCycle, int32_t movementDir) {
        CL_SetUserCmdOrigin(origin, velocity, bobCycle, movementDir, CL_GetServerTime());
    };
    import.setMapCenter = [](const float *center) { MSG_SetClientMapCenter(center); };
    // Of the sessions of Xbox LIVE, which are not here: slots, addresses for voice and mute, the nonce that names the
    // session for the leaderboards, and the skill of ranked matches.
    import.sessionSlotsChanged = [](int32_t, int32_t) {};
    import.setPlayerNetInfo = [](int32_t, const char *, const char *) {};
    import.setServerNonce = [](const char *) {};
    import.updatePlayerSkill = [](int32_t, int32_t, int32_t) {};
    import.setStat = [](int32_t, int32_t index, int32_t value) { LiveStorage_SetStat(index, value); };
    import.uploadStats = [](int32_t client) {
        base::Command_ExecuteNow("uploadStats");
        return base::Dvar_Number("csl_public_match") == 0.0 || LB_UploadPlayerStats(client);
    };
    import.awardAchievement = [](int32_t, const char *name) { base::Print(0, "Achievement: %s\n", name); };
    import.setPlayerType = [](int32_t, int32_t playerType) { CL_SetPlayerType(playerType); };
    import.getPlayerType = CL_GetPlayerType;
    import.getRankIcon = CL_GetRankIcon;
}

static void FillInput(cgameImport_t &import)
{
    import.keyCatchers = Key_GetCatchers;
    import.setKeyCatchers = Key_SetCatchers;
    import.isHudBehindMenu = Key_IsHudBehindMenu;
    import.updateInput = [](int32_t) { CL_CreateGameCommand(); };
    import.setStance = [](int32_t, int32_t stance) { CL_SetStance(stance); };
    import.resetAds = [] { CL_SetADS(false); };
    import.resetStance = CL_ResetStance;
    import.setShockLookSpeed = CL_CapTurnRate;
    import.getKeyBinding = [](int32_t localClientNum, const char *command, char *text, int32_t size) {
        char keys[256];
        const bool isBound = UI_GetKeyBindingLocalizedString(localClientNum, command, keys, true) != 0; // green
        strncpy_s(text, size, keys, _TRUNCATE); // the word for "unbound" when it has none
        return isBound;
    };
    import.getKeyBindingText = UI_GetKeyBindingLocalizedString;
    import.replaceConversion = UI_ReplaceConversionString;
}

static void FillMenus(cgameImport_t &import)
{
    import.consolePrint = [](int32_t, int32_t channel, const char *text, int32_t duration, int32_t width, int32_t flags) {
        CL_ConsolePrint(channel, text, duration, width, flags);
    };
    import.gameMessage = [](int32_t, const char *text, int32_t typewriter) { // 0x102BCB70, 0x102BCB90
        CL_ConsolePrint(CON_CHANNEL_GAME_NOTIFY, text, 0, cgv.cg_gameMessageWidth.integer,
            typewriter ? CON_MESSAGE_TYPEWRITER | CON_MESSAGE_STEADY : 0);
    };
    import.boldGameMessage = [](int32_t, const char *text) { // 0x102BCB50
        CL_ConsolePrint(CON_CHANNEL_BOLD_GAME, text, 0, cgv.cg_gameBoldMessageWidth.integer, 0);
    };
    import.openScoreboard = [](int32_t localClientNum) { UI_SetActiveMenu(localClientNum, UIMENU_SCOREBOARD); };
    import.isLiveSignedIn = [](int32_t) { return false; };
    import.showGamerCard = [](int32_t, int32_t) {};
    import.toggleMutePlayer = [](int32_t) {};
    import.isPlayerMuted = [](int32_t) { return false; };
    import.isPlayerTalking = [](int32_t) { return false; };
    import.killMessage = [](int32_t, const char *attacker, char attackerColor, const char *target, char targetColor,
                             Material *icon, float iconWidth, float iconHeight, bool horzFlipIcon) {
        CL_DeathMessagePrint(attacker, attackerColor, target, targetColor, icon, iconWidth, iconHeight, horzFlipIcon);
    };
    import.showHudMenu = [](const char *name) { Menus_ShowByName(&cgContext, name); };
    import.hideHudMenu = [](const char *name) { Menus_HideByName(&cgContext, name); };
    import.drawSayLine = Con_DrawSay;
    import.drawHudMenus = [](int32_t) { Menu_PaintAll(&cgContext); };
    import.loadHudMenus = [](int32_t localClientNum) {
        UI_LoadIngameMenus(localClientNum);
        UI_LoadHudMenus(localClientNum);
    };
    import.getHudMenuRect = [](const char *name, float *x, float *y, float *w, float *h) {
        const menuDef_t *const menu = Menus_FindByName(&cgContext, name);
        if (!menu)
            return false;
        *x = menu->window.rect.x;
        *y = menu->window.rect.y;
        *w = menu->window.rect.w;
        *h = menu->window.rect.h;
        return true;
    };
    import.getHudMenuBlur = [] { return cgContext.blurRadiusOut; };
    import.getMenuBlur = [] { return UI_IsScoreboardOpen() ? 0.0f : uiContext.blurRadiusOut; };
    import.retryScriptMenu = CG_RetryScriptMenu;
    import.loadScriptMenu = [](const char *name) { return UI_LoadScriptMenu(name) != nullptr; };
    import.openScriptMenu = [](int32_t localClientNum) {
        const NetArgs &args = CL_GetServerCommandArgs();
        if (args.Count() >= 2)
            CG_OpenScriptMenu(localClientNum, args.Int(1), args.Count() > 2 && args.Int(2) != 0);
    };
    import.closeScriptMenu = [](int32_t localClientNum) { CG_CloseScriptMenu(localClientNum, false); };
    import.closeInGameMenu = [](int32_t) { UI_CloseInGameMenu(); };
    import.closeMenusForRestart = [](int32_t) { UI_CloseAllMenus(); };
    import.isAnyMenuOpen = [] { return uiContext.openMenuCount != 0; };
    import.isScoreboardMenuOpen = [] { return UI_GetActiveMenu() == UIMENU_SCOREBOARD; };
    import.closeScoreboard = [](int32_t localClientNum) {
        if (UI_GetActiveMenu() == UIMENU_SCOREBOARD)
            UI_SetActiveMenu(localClientNum, UIMENU_NONE);
    };
    import.showWeaponCarousel = [](bool show) { UI_SetActiveMenu(0, show ? UIMENU_WEAPONCAROUSEL : UIMENU_NONE); };
    import.mapDisplayNameAtStart = UI_GetMapDisplayNameFromPartialLoadNameMatch;
}

static void FillSound(cgameImport_t &import)
{
    import.playSound = CG_PlaySoundAlias;
    import.getSoundLength = SND_GetKnownLength;
    import.playSoundByName = [](int32_t entnum, const float *origin, const char *name) { CG_PlaySoundAliasByName(entnum, origin, name); };
    import.playSoundAsMasterByName = [](int32_t entnum, const float *origin, const char *name) {
        CG_PlaySoundAliasAsMasterByName(entnum, origin, name);
    };
    import.playBlendedSoundByName = [](int32_t entnum, const float *origin, const char *name0, const char *name1, float lerp) {
        SND_PlayBlendedSoundAliases(Com_PickSoundAlias(name0), Com_PickSoundAlias(name1), lerp, entnum, origin, 0, SND_SYSTEM_CGAME);
    };
    import.fadeInSoundByName = [](int32_t entnum, const float *origin, int32_t msec, const char *name) {
        CG_FadeInSoundAliasByName(entnum, origin, msec, name);
    };
    import.playLocalSoundByName = [](const char *name, int32_t timeshift) {
        SND_PlaySoundAlias(Com_PickSoundAlias(name), 0, cg.refdef.vieworg, timeshift, SND_SYSTEM_CGAME);
    };
    import.playBlendedLocalSound = [](const char *name0, const char *name1, float lerp) {
        SND_PlayBlendedSoundAliases(Com_PickSoundAlias(name0), Com_PickSoundAlias(name1), lerp, 0, cg.refdef.vieworg, 0, SND_SYSTEM_CGAME);
    };
    import.stopSoundByName = SND_StopSoundAlias;
    import.stopSoundBus = SND_StopSoundBus;
    import.stopSounds = SND_StopSounds;
    import.setListener = SND_SetListener;
    import.resetSoundFade = [] { SND_FadeAllSounds(1.0f, 0); };
    import.fadeAllSounds = SND_FadeAllSounds;
    import.playMusic = [](int32_t localClientNum, const char *name, int32_t track, int32_t fadeMsec) {
        SND_PlayMusicAlias(localClientNum, Com_PickSoundAlias(name), track, fadeMsec, SND_SYSTEM_CGAME);
    };
    import.stopMusic = SND_StopMusic;
    import.setReverb = SND_SetEnvironmentEffects;
    import.deactivateReverb = SND_DeactivateEnvironmentEffects;
    import.setBusVolumes = SND_SetBusVolumes;
    import.setBusVolumesFromShock = [](int32_t priority, int32_t shock, int32_t fadeMsec) {
        SND_SetBusVolumes(priority, cg_shellshockParms[shock].sound.busVolume, fadeMsec);
    };
    import.deactivateBusVolumes = SND_DeactivateBusVolumes;
}

// What the marks on an entity remember of its models.
struct DObjModelParents
{
    const XModel *const *models = nullptr;
    uint32_t boneNames[FX_MARK_MAX_MODELS] = {}; // script strings of the bones that the models hang on
    int32_t count = 0;

    explicit DObjModelParents(const DObj_s *obj)
    {
        if (!obj)
            return;
        models = obj->models;
        count = obj->numModels;
        for (int32_t i = 0; i < count; ++i)
        {
            const char *name = DObjGetModelParentBoneName(obj, i);
            boneNames[i] = name ? Zone_InternString(name) : 0;
        }
    }
};

static void FillEffects(cgameImport_t &import)
{
    import.registerEffect = FX_Register;
    import.initEffects = [](int32_t) { FX_InitSystem(); };
    import.setEffectsTime = FX_SetNextUpdateTime;
    import.setEffectsCamera = [](const refdef_t *refdef) {
        FxViewParms view;
        view.tanHalfFovX = refdef->tanHalfFovX;
        view.tanHalfFovY = refdef->tanHalfFovY;
        memcpy(view.origin, refdef->vieworg, sizeof(view.origin));
        memcpy(view.axis, refdef->viewaxis, sizeof(view.axis));
        memcpy(view.viewOffset, refdef->viewOffset, sizeof(view.viewOffset));
        // Without r_zfar the DLL takes the distance at 0x11057334, which nothing sets.
        FX_SetNextUpdateCamera(view, (float)base::Dvar_Number("r_zfar"));
    };
    import.updateEffects = [](int32_t) { FX_UpdateNonDependent(); };
    import.finishEffects = [](int32_t) {
        FX_UpdateRemaining();
        FX_EndUpdate();
        FX_GenerateMarkVertsForWorld();
        FX_SortEffects(FX_GetSystem());
        FX_AddNonSpriteDrawSurfs();
    };
    import.rewindEffects = FX_RewindTo;
    import.playOrientedEffect = FX_PlayOrientedEffect;
    import.playBoltedEffect = FX_PlayBoltedEffect;
    import.spawnOrientedEffect = FX_SpawnOrientedEffect;
    import.retriggerEffect = FX_RetriggerEffect;
    import.setEffectTint = [](FxEffect *effect, uint32_t color) { FX_SetEffectTint(effect, (const uint8_t *)&color); };
    import.stopEffect = [](FxEffect *effect) {
        FX_StopEffect(FX_GetSystem(), effect);
        FX_DelRefToEffect(FX_GetSystem(), effect);
    };
    import.throughWithEffect = FX_ThroughWithEffect;
    import.killEffectDef = FX_KillEffectDef;
    static FxMarkDObjUpdateContext marksUpdate;
    import.beginMarksUpdate = [](DObj_s *obj) {
        const DObjModelParents parents(obj);
        FX_MarkEntBeginDobjUpdate(&marksUpdate, parents.models, parents.boneNames, parents.count);
    };
    import.endMarksUpdate = [](int32_t entnum, DObj_s *obj) {
        const DObjModelParents parents(obj);
        FX_MarkEntEndDobjUpdate(&marksUpdate, entnum, parents.models, parents.boneNames, parents.count);
    };
    import.detachMarks = FX_MarkEntDetachAll;
    import.addBeam = FX_Beam_Add;
    import.addPostLight = FX_PostLight_Add;
}

// Something that a weapon threw or that fell. jb_mp_s: 0x102B7FA0
static intptr_t CreatePhysicsObject(int32_t entnum, const float *origin, const float *angles, const float *velocity, const PhysPreset *preset)
{
    const DObj_s *obj = CG_GetClientDObj(entnum);
    if (!obj || !preset || !Phys_IsInitialized())
        return 0;
    float quat[4];
    anim_math::AnglesToQuat(angles, quat);
    gjk_base_t *geom = Phys_CreateModelsGeom(obj->models, obj->numModels, (uintptr_t)&cg_entities[entnum], false);
    PhysObj *body = Phys_ObjCreate(PHYS_WORLD_FX, origin, quat, geom, preset, -1);
    if (!body)
        return 0;
    float dir[3] = { velocity[0], velocity[1], velocity[2] };
    const float speed = bg_math::Vec3Normalize(dir);
    // The place of the hit is the entity's speed, not its origin: so in the DLL.
    Phys_ObjBulletImpact(body, cg_entities[entnum].currentState.pos.trDelta, dir, speed, preset->bulletForceScale);
    return (intptr_t)body;
}

// False: it has come to rest, and this is its last pose. jb_mp_s: 0x102B7D80, and what calls it
static bool GetPhysicsObjectPose(intptr_t handle, float *origin, float (*axis)[3])
{
    const PhysObj *body = (const PhysObj *)handle;
    float quat[4];
    Phys_ObjGetPose(body, origin, quat);
    anim_math::ConvertQuatToMat(quat, 2.0f, axis);
    return !Phys_ObjIsAsleep(body);
}

// In 0x10422280: what explodes pushes bodies, then loose things.
static void PhysicsExplosion(int32_t localClientNum, bool isCylinder, const float *origin, float innerRadius, float outerRadius,
    const float *impulse, float scale, int32_t innerDamage, int32_t outerDamage, bool isServerEvent)
{
    Ragdoll_ExplosionEvent(isCylinder, origin, innerRadius, outerRadius, impulse, scale);
    DynEntExplosion explosion{ origin, isCylinder, innerRadius, outerRadius, { impulse[0], impulse[1], impulse[2] }, scale, innerDamage,
        outerDamage, isServerEvent };
    DynEntCl_ExplosionEvent(localClientNum, explosion);
}

// jb_mp_s: 0x102EB7A0, with the eyes from 0x10295560 and 0x10295610
static void DynEntMeleeEvent(int32_t localClientNum, int32_t entnum)
{
    const entityState_t &s = cg_entities[entnum].nextState;
    if (!s.weapon)
        return;
    float eye[3], angles[3], axis[3][3];
    if (CG_IsPlayerFollowed() && entnum == cg.nextSnap->ps.clientNum)
    {
        memcpy(eye, cg.refdef.vieworg, sizeof(eye));
        memcpy(angles, cg.predictedPlayerState.viewangles, sizeof(angles));
    }
    else
    {
        memcpy(eye, s.lerp.pos.trBase, sizeof(eye));
        memcpy(angles, cg.bgs.clientinfo[s.clientNum].playerAngles, sizeof(angles));
        if (entnum < com_playerSlots)
            eye[2] += s.lerp.eFlags & EF_PRONE ? 11.0f : s.lerp.eFlags & EF_CROUCHING ? 40.0f : 60.0f;
    }
    bg_math::AngleVectors(angles, axis[0], axis[1], axis[2]);
    DynEntCl_MeleeEvent(localClientNum, entnum, eye, axis, bgv.player_meleeRange.value, bgv.player_meleeWidth.value,
        bgv.player_meleeHeight.value, BG_GetWeaponDef(s.weapon)->iMeleeDamage);
}

static void FillPhysics(cgameImport_t &import)
{
    import.createPhysicsObject = CreatePhysicsObject;
    import.getPhysicsObjectPose = GetPhysicsObjectPose;
    import.destroyPhysicsObject = [](intptr_t body) { Phys_ObjDestroy((PhysObj *)body); };
    import.createRagdoll = [](int32_t localClientNum, int32_t entnum, bool settled, bool forKillcam, const float *velocity) {
        return Ragdoll_CreateForDObj(localClientNum, entnum, settled, !forKillcam, velocity);
    };
    import.releaseRagdoll = Ragdoll_Release;
    import.getRagdollOrigin = Ragdoll_GetRootOrigin;
    import.physicsExplosion = PhysicsExplosion;
    import.physicsCommand = [](int32_t localClientNum) {
        const NetArgs &args = CL_GetServerCommandArgs();
        std::vector<const char *> argv;
        for (int32_t i = 0; i < args.Count(); ++i)
            argv.push_back(args[i]);
        DynEnt_ServerCommand(localClientNum, (int32_t)argv.size(), argv.data());
    };
    import.launchPhysics = [](int32_t localClientNum, int32_t entnum, int32_t part, const float *position, const float *force) {
        DynEntCl_DestroyEvent(localClientNum, (uint32_t)entnum, (DynEntityDrawType)part, position, force);
    };
    import.initDynamicEntities = DynEntCl_InitEntities;
    import.resetDynamicEntities = DynEntCl_Shutdown;
    import.processDynamicEntities = DynEntCl_ProcessEntities;
    import.dynEntMeleeEvent = DynEntMeleeEvent;
    import.bulletHitDynEntities = [](int32_t localClientNum, int32_t sourceEntity, const float *start, const float *end, int32_t damage) {
        DynEntCl_BulletHitEvent(localClientNum, sourceEntity, start, end, damage, false);
    };
    // Nothing in multiplayer has the asset that these need (docs/PHYSICS.md).
    import.destructibleHit = [](int32_t, const float *, const float *, int32_t) {};
    import.freeDestructible = [](void *) {};
    import.freeIKEntity = [](int32_t entnum) { IK_FreeEntity(entnum, false); };
}

static void FillCollision(cgameImport_t &import)
{
    import.loadCollision = [](const char *name) {
        // The server of this program has loaded it.
        if (CL_IsLocalServer())
            return;
        uint32_t checksum = 0;
        CM_LoadMap(name, &checksum);
        const int32_t serverChecksum = (int32_t)base::Dvar_Number("mapcrc");
        if (serverChecksum && serverChecksum != (int32_t)checksum)
            CG_Error("MP_MAPDIFFERSFROMSERVER");
        CM_LinkWorld();
        BG_LoadPenetrationDepthTable(); // the server loads its own (0x102C2180)
    };
    import.getSurfaceTypeName = Com_SurfaceTypeToName;
    import.trace = CG_WorldTrace;
    import.traceBullet = CG_BulletTrace;
    import.traceMousetrap = [](trace_t *results, const float *start, const float *end, uint32_t contentMask) -> bool {
        if (!SV_IsRunning())
            return false;
        static const float zero[3]{};
        CG_WorldTrace(results, start, zero, zero, end, 0, contentMask);
        if (results->hitType != TRACE_HITTYPE_ENTITY || results->hitId >= MAX_GENTITIES)
            return false;
        return G_IsMousetrapEntity(results->hitId);
    };
    import.getAimAssistTargetPos = AimAssist_GetLockOnTargetPos;
    import.addDebugLine = R_AddDebugLine;
    import.getVisibility = FX_GetVisibility;
    import.getEntityPose = CG_GetEntityPose;
    import.getBrushModelBounds = [](int32_t index, float *mins, float *maxs) { CM_ModelBounds((uint32_t)index, mins, maxs); };
}

static void FillPicture(cgameImport_t &import)
{
    import.beginFrame = [] {
        R_ClearScene(0);
        FX_BeginUpdate();
    };
    import.loadWorld = LoadWorld;
    import.clearScene = [](int32_t localClientNum) { R_ClearScene(localClientNum); };
    import.renderScene = RenderScene;
    import.registerModel = [](const char *name) { return (XModel *)DB_FindXAssetHeader(ASSET_TYPE_XMODEL, name); };
    import.clearSkeletons = ClearSkeletons;
    import.createSkel = CreateSkeleton;
    import.linkEntityToScene = [](int32_t localClientNum, int32_t entnum, const float *origin, float radius) {
        R_LinkDObjEntity(localClientNum, (uint32_t)entnum, origin, radius);
    };
    import.removeEntityFromScene = [](int32_t localClientNum, int32_t entnum) { R_UnlinkEntity(localClientNum, (uint32_t)entnum); };
    import.addDObjToScene = AddDObjToScene;
    import.addBrushModelToScene = [](int32_t entnum, int32_t model, const float *origin, const float *angles) {
        R_AddBrushModelToScene(model, (uint32_t)entnum, origin, angles);
    };
    import.setBrushModelBounds = [](int32_t localClientNum, int32_t entnum, int32_t, const float *mins, const float *maxs, bool) {
        R_LinkBModelEntity(localClientNum, (uint32_t)entnum, mins, maxs);
    };
    import.addSprite = [](Material *material, const float *origin, float radius, float minScreenRadius, uint8_t alpha, bool fixedScreenSize) {
        FX_Sprite_Add({ material, { origin[0], origin[1], origin[2] }, { 255, 255, 255, alpha }, radius, minScreenRadius,
            fixedScreenSize ? FX_SPRITE_RAISED | FX_SPRITE_CONSTANT_SIZE : 0u });
    };
    import.addColoredSprite = [](Material *material, const float *origin, float radius, const uint8_t *rgba, bool fixedScreenSize) {
        FX_Sprite_Add({ material, { origin[0], origin[1], origin[2] }, { rgba[0], rgba[1], rgba[2], rgba[3] }, radius, 0.0f,
            fixedScreenSize ? FX_SPRITE_RAISED | FX_SPRITE_CONSTANT_SIZE : 0u });
    };
    import.initLights = InitLights;
    import.setPrimaryLight = SetPrimaryLight;
    NOT_WRITTEN(attachLight);
    import.setFog = [](bool on, const CgFog *fog, int32_t transitionMsec, int32_t time) {
        if (on && fog)
            R_SetFogFromServer(fog->start, fog->color[0], fog->color[1], fog->color[2], fog->density, fog->maxFog);
        R_SwitchFog(on ? FOG_INDEX_SERVER : FOG_INDEX_NONE, time, transitionMsec);
    };

    import.beginDraw2D = [] {
        ScrPlace_SetSafeArea(&scrPlaceView[0], s_safeArea[0].Value(), s_safeArea[1].Value());
        R_AddCmdProjectionSet2D();
    };
    import.drawPic = DrawPic;
    import.drawPicFlipST = [](float x, float y, float w, float h, float s0, float t0, float s1, float t1, int32_t horzAlign,
                               int32_t vertAlign, const float *color, Material *material) {
        ScrPlace_ApplyRect(&scrPlaceView[0], &x, &y, &w, &h, horzAlign, vertAlign);
        R_AddCmdDrawStretchPicFlipST(x, y, w, h, s0, t0, s1, t1, color, material);
    };
    import.drawText = [](const char *text, int32_t maxChars, Font_s *font, float x, float y, int32_t horzAlign, int32_t vertAlign,
                          float scale, const float *color, int32_t style) {
        UI_DrawText(&scrPlaceView[0], text, maxChars, font, x, y, horzAlign, vertAlign, scale, color, style);
    };
    import.drawStretchPic = [](float x, float y, float w, float h, const float *color, Material *material) {
        R_AddCmdDrawStretchPic(x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, color, material);
    };
    import.drawScreenText = [](const char *text, int32_t maxChars, Font_s *font, float x, float y, float xScale, float yScale,
                                const float *color, int32_t style) {
        R_AddCmdDrawText(text, maxChars, font, x, y, xScale, yScale, 0.0f, color, style);
    };
    import.applyAlign = [](float *x, float *y, int32_t horzAlign, int32_t vertAlign) {
        *x = ScrPlace_ApplyX(&scrPlaceView[0], *x, horzAlign);
        *y = ScrPlace_ApplyY(&scrPlaceView[0], *y, vertAlign);
    };
    import.getVirtualScale = [](float *x, float *y) {
        float left = 0.0f, top = 0.0f;
        *x = *y = 1.0f;
        ScrPlace_ApplyRect(&scrPlaceView[0], &left, &top, x, y, 0, 0);
    };
    import.getDisplay = [](int32_t *width, int32_t *height, float *aspect) {
        R_GetDisplaySize(width, height);
        *aspect = vidConfig.aspectRatioWindow; // jb_mp_s: 0x10E271AC
    };
    // The movie of the scope (cm_ig_scope) is single player's: here nothing loads it, and no weapon of a stock zone asks.
    import.showScopeMovie = [](bool on) {
        if (on)
            base::Dvar_SetText("sf_scope_visible", "1");
    };
    import.drawStretchPicST = [](float x, float y, float w, float h, float s0, float t0, float s1, float t1, const float *color,
                                  Material *material) {
        R_AddCmdDrawStretchPic(x, y, w, h, s0, t0, s1, t1, color, material);
    };
    import.applyRect = [](float *x, float *y, float *w, float *h, int32_t horzAlign, int32_t vertAlign) {
        ScrPlace_ApplyRect(&scrPlaceView[0], x, y, w, h, horzAlign, vertAlign);
    };
    import.drawRotatedPic = [](float x, float y, float w, float h, int32_t horzAlign, int32_t vertAlign, float angle,
                                const float *color, Material *material) {
        ScrPlace_ApplyRect(&scrPlaceView[0], &x, &y, &w, &h, horzAlign, vertAlign);
        R_AddCmdDrawStretchPicRotateXY(x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, angle, color, material);
    };
    import.drawPicRotateST = [](float x, float y, float w, float h, int32_t horzAlign, int32_t vertAlign, float centerS,
                                 float centerT, float radiusST, float scaleS, float scaleT, float angle, const float *color,
                                 Material *material) {
        ScrPlace_ApplyRect(&scrPlaceView[0], &x, &y, &w, &h, horzAlign, vertAlign);
        R_AddCmdDrawStretchPicRotateST(x, y, w, h, centerS, centerT, radiusST, scaleS, scaleT, angle, color, material);
    };
    import.drawRect = [](float x, float y, float w, float h, int32_t horzAlign, int32_t vertAlign, float size,
                          const float *color) { UI_DrawRect(&scrPlaceView[0], x, y, w, h, horzAlign, vertAlign, size, color); };
    import.getViewableWidth = [] { return scrPlaceView[0].virtualViewableMax[0] - scrPlaceView[0].virtualViewableMin[0]; };
    import.getMenuFont = UI_GetFontHandle;
    import.drawQuadPic = [](const float (*verts)[2], const float *color, Material *material) {
        R_AddCmdDrawQuadPic(verts, color, material);
    };
    import.getHudFont = [](int32_t font, float scale) {
        constexpr int32_t byScale = 0, boldByScale = 4, console = 5;
        return UI_GetFontHandle(font == 1 ? boldByScale : font == 2 ? console : byScale, scale);
    };
    // jb_mp_s: 0x10302260
    import.getTextColor = [](char code, float *rgba) {
        static const float colors[8][3] = { { 0, 0, 0 }, { 1, 0.36f, 0.36f }, { 0, 1, 0 }, { 1, 1, 0 }, { 0, 0, 1 },
            { 0, 1, 1 }, { 1, 0.36f, 1 }, { 1, 1, 1 } };
        int32_t index = code - '0';
        if (index < 0 || index > 9)
            index = 7;
        rgba[3] = 1.0f;
        if (index < 8)
        {
            std::memcpy(rgba, colors[index], sizeof(colors[index]));
            return;
        }
        const uint32_t team = g_gfxHost.getTeamColor ? g_gfxHost.getTeamColor(index) : 0xFFFFFFFFu; // red is the lowest byte
        for (int32_t i = 0; i < 4; ++i)
            rgba[i] = (float)(team >> i * 8 & 0xFF) / 255.0f;
    };
    import.textWidth = [](const char *text, int32_t maxChars, Font_s *font) { return R_TextWidth(text, maxChars, font); };
    import.saveScreen = [] { R_AddCmdSaveScreen(0); };
    import.drawShockFlashed = [](float whiteFrac, float shotFrac) { R_AddCmdBlendSavedScreenShockFlashed(whiteFrac, shotFrac, 0.0f, 0.0f, 1.0f, 1.0f); };
    import.drawShockBlurred = [](int32_t fadeMsec) { R_AddCmdBlendSavedScreenShockBlurred(fadeMsec, 0.0f, 0.0f, 1.0f, 1.0f, 0); };
}

static void FillGameCode(cgameImport_t &import)
{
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
    import.setupWeapons = [](const char *names) {
        // jb_mp_s: CG_SetupWeaponDef. The names in the server's order, so that the numbers are the same.
        if (CL_IsLocalServer())
            return;
        BG_TakeWeaponTable(WEAPON_TABLE_CLIENT);
        std::string all = names;
        for (size_t start = all.find_first_not_of(' '); start != std::string::npos; start = all.find_first_not_of(' ', start))
        {
            const size_t end = std::min(all.find(' ', start), all.size());
            BG_GetWeaponIndexForName(all.substr(start, end - start).c_str(), nullptr);
            start = end;
        }
    };
    import.playerTouchesItem = BG_PlayerTouchesItem;
    import.canItemBeGrabbed = BG_CanItemBeGrabbed;
    import.getPlayerTypeViewKick = [](int32_t playerType, float *scale, float *max) {
        if (const PlayerTypeDef *def = BG_GetPlayerTypeDef(playerType))
        {
            *scale = def->viewKickScale;
            *max = def->viewKickMax;
        }
    };
    import.getPlayerTypeBreathHoldTime = [](int32_t) { return BG_GetPlayerBreathHoldTime(&cg.predictedPlayerState); };
    import.takePlayerWeapon = BG_TakePlayerWeapon;
    import.weaponFireRecoil = BG_WeaponFireRecoil;
    import.getTotalAmmoReserve = BG_GetTotalAmmoReserve;
    import.areWeaponsFull = [](const playerState_t *ps, int32_t weapon) { // 0x102A9620: one of each kind that is asked for
        return BG_PlayerWeaponCountTypes(ps, BG_GetWeaponDef((uint32_t)weapon)->inventoryType) >= 1;
    };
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
    import.coverMoveAimFade = [](const playerState_t *ps) {
        return CG_CustomCameraActive() ? 1.0f : Cover_GetMoveAimPlayerAlpha(ps);
    };
    import.coverShowsReticle = Cover_ShowsReticle;
    import.coverCanFire = Cover_CanFire;
    import.getCoverCameraPos = Cover_GetCameraPos;
    import.getTowardCoverYaw = Cover_GetTowardSurfaceYaw;
    import.looksAwayFromCover = Cover_ShouldEnterModeMoveAim;
    import.isYawInCoverAimRange = Cover_IsYawInAimRange;
    import.isViewInCoverCornerRange = Cover_IsViewInCornerRange;
    import.getAngleAroundCover = Cover_GetAngleAroundWall;
    import.getViewAngles = [](float *angles) { std::memcpy(angles, CL_GetViewAngles(), sizeof(float[3])); };
    import.setViewAngles = [](const float *angles) {
        for (int32_t i = 0; i < 3; ++i)
            CL_SetViewAngle(i, angles[i]);
    };
    import.setCoverView = R_SetCoverView;
    import.addLeanToPosition = G_AddLeanToPosition;
    import.createPlayerAnims = [] {
        bgs_t *const before = bgs;
        bgs = &cg.bgs;
        bgs->findEntityByTargetname = CG_FindEntityByTargetname;
        BG_LoadPlayerAnims();
        bgs = before;
        // SUQOS: DEVIATION - only with the fixes of the Client mod. The DLL reads the player types when a game is
        // hosted; a client that never hosted moves with the dvars and predicts sprinting and falling wrong.
        if (bg_usesConsolation)
            BG_LoadPlayerTypes();
    };
    NOT_WRITTEN(createTurretAnims);
    NOT_WRITTEN(getHelicopterAnims);
    import.allocAnimTree = [](size_t size) { return calloc(1, size); };
    import.freeAnimTree = [](void *memory, size_t) { free(memory); };
    import.updatePlayerDObj = [](int32_t localClientNum, DObj_s *obj, const entityState_t *s, clientInfo_t *ci, bool ignoresCollision) {
        BG_UpdatePlayerDObj(localClientNum, obj, s, ci, ignoresCollision ? 0xFFFFFFFFu : 0u);
    };
    import.playerAnimation = BG_PlayerAnimation;
    import.coverPlayerAnim = [](int32_t localClientNum, const centity_t *cent, clientInfo_t *ci, int32_t msec) {
        Cover_UpdateAnims(localClientNum, &cent->nextState, ci, msec);
    };
    import.coverCleanup = Cover_Cleanup;
    import.playerDoControllersSetup = BG_Player_DoControllersSetup;
    // jb_mp_s: 0x1044CAA0
    import.doControllers = [](const cpose_t *pose, DObj_s *obj, uint32_t *partBits) {
        uint32_t oldAnimBits[DOBJ_MAX_PART_BITS];
        memcpy(oldAnimBits, obj->skel.partBits.anim, sizeof(oldAnimBits));
        if (pose->eType == ET_PLAYER && pose->info.player.control)
            BG_Player_DoControllers((const clientControllers_t *)pose->info.player.control, obj, partBits);
        else if (pose->eType == ET_MG42)
        {
            const CEntTurretInfo &turret = pose->info.turret;
            float angles[3] = { 0.0f, 0.0f, 0.0f };
            if (turret.playerUsing && turret.viewAngles)
            {
                const double dp = (double)(turret.viewAngles[0] - pose->angles[0]) * (1.0 / 360.0);
                angles[0] = (float)((dp - std::round(dp)) * 360.0);
                const double dy = (double)(turret.viewAngles[1] - pose->angles[1]) * (1.0 / 360.0);
                angles[1] = (float)((dy - std::round(dy)) * 360.0);
            }
            else
            {
                angles[0] = turret.pitch;
                angles[1] = turret.yaw;
            }
            DObjSetLocalTag(obj, partBits, turret.tag_pivot, nullptr, angles);
            DObjSetLocalTag(obj, partBits, turret.tag_aim, nullptr, angles);
            const float barrelAngles[3] = { turret.barrelPitch, 0.0f, 0.0f };
            DObjSetLocalTag(obj, partBits, turret.tag_flash, nullptr, barrelAngles);
        }
        BG_DoBaseOriginController(pose->origin, pose->angles, cg.refdef.viewOffset, obj, oldAnimBits);
        const Ragdoll *const ragdoll = pose->killcamRagdoll ? pose->killcamRagdoll : pose->ragdoll;
        if (pose->hasPhysJoints && ragdoll)
            Ragdoll_DoControllers(ragdoll, obj, partBits);
    };
    import.getPlayerModelPart = BG_GetPlayerModelPart;
    import.updateBobSway = BG_BobSway_Update;
    import.setClientBob = BG_SetClientBob;
    import.freeClientScriptData = [](clientInfo_t *ci) { Cover_FreeAnimData(&ci->cover); };
    import.updateIK = IK_UpdateTime;
    import.setIKTeleportTime = IK_RegisterTeleport;
    import.registerIKWeaponFire = IK_RegisterWeaponFire;
    import.byteToDir = [](uint8_t dir, float *out) { bg_math::ByteToDir(dir, out); };
    import.initAimAssist = [](int32_t) {
        AimAssist_Init();
        // Cover fades its animations with these curves.
        static GraphFloat graphs[4]; // jb_mp_s: 0x1149E108, AimAssist_Init 0x1027CA90
        for (int32_t i = 0; i < 4; ++i)
            GraphFloat_Load(&graphs[i], ("aim_assist/view_input_" + std::to_string(i) + ".graph").c_str());
        g_xanimHooks.getBlendGraphValue = [](int32_t graph, float frac) {
            return graphs[graph].knotCount ? GraphFloat_GetValue(graphs[graph], frac) : frac;
        };
    };
    import.clearAimTargets = [](int32_t) { AimTarget_ClearTargetList(); };
    import.addAimTarget = [](int32_t, const centity_t *cent) { AimTarget_ProcessEntity(cent); };
    import.updateAimTargets = [](int32_t, float x, float y) { AimAssist_UpdateScreenTargets(x, y); };
}

// ---- the client ----

static CLGame MakeClientGame()
{
    CLGame game;
    game.init = [](int32_t serverMessageNum, int32_t serverCommandSequence, int32_t clientNum) {
        CG_Init(0, serverMessageNum, serverCommandSequence, clientNum);
    };
    game.shutdown = [] {
        CG_Shutdown(0);
        BG_ReleaseWeaponTable(WEAPON_TABLE_CLIENT);
        ScrPlace_SetSafeArea(&scrPlaceView[0], 1.0f, 1.0f); // the menus use the whole screen
    };
    game.time = [] { return cg.time; };
    game.buttonsBlockedUntil = [] { return cg.inputBlockedUntil; };
    game.predictedPlayerState = []() -> const playerState_t * { return &cg.predictedPlayerState; };
    game.canUseAltScope = [] { return BG_UsingSniperScope(&cg.predictedPlayerState); };
    game.setAltScope = [](bool pressed) { cg.unknown_58BF4 = pressed; };
    game.isAltScope = [] { return cg.unknown_58BF4 != 0; };
    // jb_mp_s: 0x102FBC80
    game.isDrivingVehicle = [] {
        return cg.predictedPlayerState.viewlocked_entNum != ENTITYNUM_NONE && !cg.predictedPlayerState.viewlocked;
    };
    game.vehicleViewAngles = [](float *pitch, float *yaw) {
        *pitch = cg.refdefViewAngles[0];
        *yaw = cg.refdefViewAngles[1];
    };
    game.updateWeaponMenu = CG_CheckWeaponCarouselHold;
    game.openWeaponMenu = CG_GroupInventoryItems;
    game.closeWeaponMenu = [](bool wasLong) {
        if (!wasLong)
            return CG_NextWeapon_f();
        CG_WeaponMenu_Select();
        CG_WeaponMenu_f();
    };
    game.blockWeaponSelection = [](int32_t milliseconds) { cg.weaponSelectionBlocked = cg.time + milliseconds; };
    // No multiplayer map has any, so there is only the end of the list. docs/NET_PROTOCOL.md
    game.readDestructibles = [](msg_t *msg) {
        if (MSG_ReadShort(msg) != 1023)
            throw std::runtime_error("The gamestate has destructibles, which are not written yet");
    };
    return game;
}

bool CG_GetEntityPose(int32_t entnum, float *origin, float *angles)
{
    if (entnum < 0 || entnum >= MAX_GENTITIES)
        return false;
    const cpose_t &pose = entnum == cg.predictedPlayerState.clientNum ? cg.predictedPlayerEntity.pose : cg_entities[entnum].pose;
    memcpy(origin, pose.origin, sizeof(pose.origin));
    memcpy(angles, pose.angles, sizeof(pose.angles));
    return true;
}

// jb_mp_s: inlined in 0x103FCE20, 0x103FCBC0, 0x10400CD0
void CG_GetSoundEntityOrientation(int32_t entnum, float *origin, float (*axis)[3])
{
    const cpose_t &pose = CG_GetEntity(entnum)->pose;
    memcpy(origin, pose.origin, sizeof(pose.origin));
    anim_math::AnglesToAxis(pose.angles, axis);
}

int32_t CG_GetSoundEntityType(int32_t entnum)
{
    return CG_GetEntity(entnum)->nextState.eType;
}

// jb_mp_s: 0x102BD280, 0x10302950
void CG_PrintSubtitle(const char *text, int32_t msec)
{
    int32_t width, height;
    float aspect;
    cgi.getDisplay(&width, &height, &aspect);
    CL_ConsolePrint(CON_CHANNEL_SUBTITLES, cgi.localize(text), msec,
        aspect > 1.3333334f ? cgv.cg_subtitleWidthWidescreen.integer : cgv.cg_subtitleWidthStandard.integer, 0);
}

float CG_GetSubtitleMinTime()
{
    return cgv.cg_subtitleMinTime.value;
}

void CG_ConnectImports()
{
    cgameImport_t import{};
    FillGeneral(import);
    FillConnection(import);
    FillInput(import);
    FillMenus(import);
    FillSound(import);
    FillEffects(import);
    FillPhysics(import);
    FillCollision(import);
    FillPicture(import);
    FillGameCode(import);
    CG_SetImports(import);
    CG_RegisterDvars();
    AimAssist_RegisterDvars();
    RegisterSafeAreaDvars();
    CL_SetGame(MakeClientGame());
}

bool CG_DrawGameView()
{
    if (CL_GetConnectionState() != CA_ACTIVE)
        return false;
    UpdateDvars();
    cgi.getDisplay(&cgs.viewWidth, &cgs.viewHeight, &cgs.viewAspect); // vid_restart changes it
    R_BeginSceneFrame();
    return CG_DrawActiveFrame(0, CL_GetServerTime(), DEMO_TYPE_NONE, CUBEMAPSHOT_NONE, 0, 1);
}

// ---- the menus' questions ----

static const char *OwnTeamName(bool other)
{
    static const char *const names[] = { "TEAM_FREE", "TEAM_AXIS", "TEAM_ALLIES", "TEAM_SPECTATOR" };
    if (CL_GetConnectionState() < CA_PRIMED || cg.clientNum < 0 || cg.clientNum >= com_playerSlots)
        return names[0];
    const clientInfo_t &ci = cg.bgs.clientinfo[cg.clientNum];
    const uint32_t team = ci.infoValid ? (uint32_t)ci.team : 0;
    if (team > 3)
        return "";
    return names[other && team == 1 ? 2 : other && team == 2 ? 1 : team];
}

void CG_FillMenuImports(UiClientImports *imports)
{
    imports->connectionState = [] { return (int32_t)CL_GetConnectionState(); };
    // Before the network starts there is no gamestate to ask.
    imports->configString = [](int32_t index) -> const char * { return CL_GetConnectionState() >= CA_LOADING ? CL_GetConfigString(index) : ""; };
    imports->scriptMainMenu = [] { return (const char *)cg.scriptMainMenu; };
    imports->isIngame = [] { return CL_GetConnectionState() == CA_ACTIVE; };
    imports->isFlashbanged = CG_IsFlashbanged;
    imports->isInKillcam = [] { return cg.inKillCam != 0; };
    // jb_mp_s: 0x102B0F60
    imports->isDead = [](int32_t) {
        if (CL_GetConnectionState() < CA_PRIMED || !cg.nextSnap)
            return false;
        const playerState_t &ps = cg.nextSnap->ps;
        return !ps.stats[STAT_HEALTH] || !(ps.otherFlags & 4) || ps.otherFlags & 2;
    };
    imports->isScoped = [](int32_t) { return CG_IsScoped(); };
    imports->isSelectingLocation = [] { return cg.predictedPlayerState.locationSelectionInfo != 0; };
    // jb_mp_s: 0x102B0F40
    imports->clipAmmo = [](int32_t) -> int32_t {
        if (!cg.nextSnap)
            return 0;
        const playerState_t &ps = cg.nextSnap->ps;
        return ps.ammoclip[BG_GetWeaponDef(ps.weapon)->iClipIndex];
    };
    // jb_mp_s: 0x102C9B50
    imports->aimsJavelin = [](int32_t) {
        const int32_t weapon = CG_GetViewmodelWeapon(&cg.predictedPlayerState);
        return weapon > 0 && cg.predictedPlayerState.fWeaponPosFrac == 1.0f && BG_GetWeaponDef(weapon)->overlayInterface == 1;
    };
    // jb_mp_s: 0x102B19C0, 0x102B1920
    imports->teamName = [](int32_t) { return OwnTeamName(false); };
    imports->otherTeamName = [](int32_t) { return OwnTeamName(true); };
    // jb_mp_s: 0x102FFEC0
    imports->isServerListPlayer = [](int32_t clientNum, char *name, int32_t size) {
        *name = 0;
        for (int32_t i = 0; cg.nextSnap && i < cg.nextSnap->numClients; ++i)
        {
            const clientState_t &client = cg.nextSnap->clients[i];
            if (client.clientIndex != clientNum)
                continue;
            if (client.clanAbbrev[0])
                snprintf(name, (size_t)size, "[%s]%s", client.clanAbbrev, client.name);
            else
                snprintf(name, (size_t)size, "%s", client.name);
            return true;
        }
        return false;
    };
    imports->maxClients = [] { return CL_GetConnectionState() >= CA_PRIMED ? cgs.maxclients : 0; };
    imports->teamScore = [](int32_t team) -> int32_t { return team >= 0 && team < 4 ? cg.teamScores[team] : 0; };
    imports->nightvision = [](int32_t) { return CG_LookingThroughNightVision(); };
    // jb_mp_s: 0x102CA630
    imports->team = [](int32_t) -> int32_t {
        const int32_t clientNum = cg.predictedPlayerState.clientNum;
        return cg.nextSnap && clientNum >= 0 && clientNum < com_playerSlots ? cg.nextSnap->clients[clientNum].team : TEAM_FREE;
    };
    imports->drawGameMessageWindow = [](int32_t, int32_t window, int32_t x, int32_t y, int32_t horzAlign, int32_t vertAlign,
                                         Font_s *font, float textScale, const float *color, int32_t textStyle,
                                         int32_t textAlignMode, int32_t mode) {
        Con_DrawGameMessageWindow(window, x, y, horzAlign, vertAlign, font, textScale, color, textStyle, textAlignMode, mode);
    };
    imports->ownerDraw = [](int32_t localClientNum, const rectDef_s &rect, float, float, int32_t ownerDraw, int32_t, Font_s *font,
                             float textScale, const float *color, Material *material, int32_t textStyle, int32_t,
                             const rectDef_s &parentRect) {
        CG_OwnerDraw(localClientNum, rect, parentRect, ownerDraw, textScale, font, color, material, textStyle);
    };
    imports->connectionInfo = [](int32_t *state, int32_t *packets, const char **server, const char **message) {
        *state = (int32_t)CL_GetConnectionState();
        *packets = CL_ConnectPacketCount();
        *server = CL_ServerName();
        *message = CL_ServerMessage();
    };
}

static void PrintMovement(const char *side, const playerState_t &ps)
{
    base::Print(0, "%s: ground %i, z %.3f, velocity %.1f %.1f %.1f, spread %.1f, pm_type %i, pm_flags %x, eFlags %x, "
                   "weapon state %i, height %.1f\n",
        side, ps.groundEntityNum, ps.origin[2], ps.velocity[0], ps.velocity[1], ps.velocity[2], ps.aimSpreadScale,
        (int32_t)ps.pm_type, ps.pm_flags, ps.eFlags, (int32_t)ps.weaponstate, ps.viewHeightCurrent);
    base::Print(0, "%s: cover %x %x %x, climbing %i %i %x, legs %i for %i, torso %i for %i, gravity %i, speed %i\n", side,
        ps.coverState.flags, ps.coverState.layerFlags, ps.coverState.cover_ex_flags, (int32_t)ps.travState.type,
        ps.travState.anim, ps.travState.flags, ps.legsAnim & ~0x200, ps.legsTimer, ps.torsoAnim & ~0x200, ps.torsoTimer,
        ps.gravity, ps.speed);
    const animation_t *const anims = cg.bgs.animScriptData.animations;
    base::Print(0, "%s: legs \"%s\", torso \"%s\" of %i, weapon %i, events %i\n", side,
        anims[ps.legsAnim & 0x1FF].name, anims[ps.torsoAnim & 0x1FF].name, cg.bgs.animScriptData.numAnimations,
        ps.weapon, ps.eventSequence);
    static const float mins[3] = { -15.0f, -15.0f, 0.0f };
    static const float maxs[3] = { 15.0f, 15.0f, 70.0f };
    const float start[3] = { ps.origin[0], ps.origin[1], ps.origin[2] + 0.25f };
    const float end[3] = { ps.origin[0], ps.origin[1], ps.origin[2] - 64.0f };
    trace_t trace;
    CG_WorldTrace(&trace, start, mins, maxs, end, ps.clientNum, 0x2810011);
    base::Print(0, "%s: ground below at %.4f of 64, solid %i %i, walkable %i, normal %.2f %.2f %.2f, hit %i\n", side,
        trace.fraction, trace.startsolid, trace.allsolid, trace.walkable, trace.normal[0], trace.normal[1],
        trace.normal[2], trace.hitId);
}

void CG_PrintPlayer()
{
    if (CL_GetConnectionState() != CA_ACTIVE)
        return;
    PrintMovement("client", cg.predictedPlayerState);
    if (SV_IsRunning())
        PrintMovement("server", *G_GetPlayerState(cg.predictedPlayerState.clientNum));
    const playerState_t &ps = cg.predictedPlayerState;
    base::Print(0, "player: at %.1f %.1f %.1f, speed %.1f, angles %.1f %.1f, health %i, weapon %i, pm_type %i, keys %x\n", ps.origin[0],
        ps.origin[1], ps.origin[2], sqrtf(ps.velocity[0] * ps.velocity[0] + ps.velocity[1] * ps.velocity[1]), ps.viewangles[0],
        ps.viewangles[1], ps.stats[STAT_HEALTH], (int32_t)ps.weapon, (int32_t)ps.pm_type, Key_GetCatchers());
    const int32_t self = cg.predictedPlayerEntity.nextState.number;
    const entityState_t &state = cg.predictedPlayerEntity.nextState;
    const DObj_s *body = CG_GetClientDObj(self);
    base::Print(0, "body: entity %i, type %i, flags %x, info %i, third person %i, eye %.1f %.1f %.1f, view %.1f %.1f %.1f\n", self,
        state.eType, state.lerp.eFlags, cg.bgs.clientinfo[ps.clientNum].infoValid, cg.renderingThirdPerson, cg.predictedEye[0],
        cg.predictedEye[1], cg.predictedEye[2], cg.refdef.vieworg[0], cg.refdef.vieworg[1], cg.refdef.vieworg[2]);
    std::string models;
    for (int32_t i = 0; body && i < body->numModels; ++i)
        models += std::string(" ") + body->models[i]->name;
    if (body)
        base::Print(0, "body: %i bones, fade %x %.2f,%s\n", body->numBones, body->fadeMask, body->fadeAlpha, models.c_str());
    else
        base::Print(0, "body: none\n");
    if (body)
    {
        DObjDisplayAnim(body, "body: ");
        float axis[3][3];
        anim_math::AnglesToAxis(cg.predictedPlayerEntity.pose.angles, axis);
        for (const char *tag : { "faketorso", "spinelower", "spinemid", "spineupper", "head", "tag_camera", "r_upperarm", "r_forearm", "r_wrist", "l_wrist", "tag_weapon_right", "tag_flash" })
        {
            float pos[3], in[3];
            if (!CG_DObjGetWorldTagPos(&cg.predictedPlayerEntity.pose, const_cast<DObj_s *>(body), Zone_InternString(tag), pos))
                continue;
            for (int32_t i = 0; i < 3; ++i)
                pos[i] -= cg.predictedPlayerEntity.pose.origin[i];
            for (int32_t i = 0; i < 3; ++i)
                in[i] = pos[0] * axis[i][0] + pos[1] * axis[i][1] + pos[2] * axis[i][2];
            base::Print(0, "  %-18s %8.3f %8.3f %8.3f\n", tag, in[0], in[1], in[2]);
        }
        base::Print(0, "  fov tan %.3f %.3f, znear %.2f\n", cg.refdef.tanHalfFovX, cg.refdef.tanHalfFovY, cg.refdef.zNear);
    }
}

} // namespace qos
