// Weapons in the hands of the players: models, animations, shots and their hits. cgame/cg_weapons.cpp of the original.
//
// With cg_viewPersBond, the default, the player sees his own body and the weapon in its hands. The separate view model
// of CoD4 is still there for cg_viewPersBond 0.

#include "cg_local.h"
#include "cg_math.h"
#include "cg_text.h"

#include "bgame/bg_bullet.h"
#include "bgame/bg_cover_local.h"
#include "database/zone/zone_stream.h"
#include "qcommon/cm_public.h"
#include "qcommon/cm_surfaceflags.h"
#include "xanim/dobj_management.h"

#include <cstdio>
#include <cstring>

namespace qos
{

using namespace bg_math;

constexpr int32_t VIEWMODEL_DOBJ_HANDLE = MAX_GENTITIES; // + weapon

int32_t CG_GetWeaponCount()
{
    return cgi.getNumWeapons();
}

// The weapons of the server: their names in one configstring. jb_mp_s: 0x10299C00
void CG_SetupWeaponDef()
{
    cgi.setupWeapons(CG_ConfigString(CS_ITEMS));
}

// ---- registration ----

static const char *CG_TranslateWeaponName(const WeaponDef *weapDef, const char *what, const char *text)
{
    if (!text || !text[0])
        return "";
    const char *translated = cgi.localize(text);
    if (translated)
        return translated;
    CG_PrintWarning(CON_CHANNEL_PLAYERWEAP, "WARNING: Weapon %s: Could not translate %s \"%s\"\n",
        weapDef->szInternalName, what, text);
    return text;
}

// The view model with its 34 animations. 0x1029B7F0
static void CG_RegisterViewModel(int32_t localClientNum, int32_t weapon, const WeaponDef *weapDef, weaponInfo_t *info)
{
    const char *idle = weapDef->szXAnims[WEAP_ANIM_IDLE];
    if (!cgv.cg_viewPersBond.enabled && (!idle || !idle[0]))
        CG_Error("CG_RegisterWeapon: No idle anim specified for [%s]", weapDef->szDisplayName);
    XAnim_s *anims = XAnimCreateAnims("VIEWMODEL", NUM_WEAP_ANIMS, cgi.allocAnimTree);
    XAnimBlend(anims, WEAP_ANIM_ROOT, "root", 1, NUM_WEAP_ANIMS - 1, 0);
    for (int32_t i = 1; i < NUM_WEAP_ANIMS; ++i)
    {
        const char *name = weapDef->szXAnims[i];
        XAnimCreate(anims, (uint32_t)i, name && name[0] ? name : idle);
    }
    for (int32_t i : { WEAP_ANIM_ADS_UP, WEAP_ANIM_ADS_DOWN })
    {
        if (weapDef->szXAnims[i] && weapDef->szXAnims[i][0] && XAnimIsLooped(anims, (uint32_t)i))
            CG_Error("CG_RegisterWeapon: ADS anim [%s] cannot be looping", weapDef->szXAnims[i]);
    }
    info->tree = XAnimCreateTree(anims, cgi.allocAnimTree);
    const DObjModel_s model = { weapDef->gunXModel, 0, false };
    DObj_s *obj = Com_ClientDObjCreate(&model, 1, info->tree, VIEWMODEL_DOBJ_HANDLE + weapon, localClientNum, false);
    info->viewModelDObj = obj;
    info->handModel = weapDef->handXModel;
    XAnimClearTreeGoalWeights(info->tree, WEAP_ANIM_ROOT, 0.0f);
    XAnimSetGoalWeight(obj, WEAP_ANIM_ROOT, 1.0f, 0.0f, 1.0f, 0, 1, false);
    XAnimSetGoalWeight(obj, WEAP_ANIM_IDLE, 1.0f, 0.0f, 1.0f, 0, 1, false);
    if (weapDef->szXAnims[WEAP_ANIM_ADS_DOWN] && weapDef->szXAnims[WEAP_ANIM_ADS_DOWN][0])
    {
        XAnimSetGoalWeight(obj, WEAP_ANIM_ADS_DOWN, 1.0f, 0.0f, 0.0f, 0, 1, false);
        XAnimSetTime(info->tree, WEAP_ANIM_ADS_DOWN, 1.0f);
    }
    DObjUpdateClientInfo(obj, 0.05f, false);
}

// jb_mp_s: 0x1029B7A0
void CG_RegisterWeapon(int32_t localClientNum, int32_t weapon)
{
    if (!weapon || cg_weaponsArray[weapon].registered)
        return;
    weaponInfo_t *info = &cg_weaponsArray[weapon];
    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);
    *info = {};
    info->registered = 1;
    info->iPrevAnim = -1;
    if (weapDef->gunXModel)
        CG_RegisterViewModel(localClientNum, weapon, weapDef, info);
    // The use hint of a weapon that lies there shows its picture.
    cgMedia.hintMaterials[HINT_FIRST_WEAPON + weapon] = weapDef->hudIcon ? weapDef->hudIcon : cgMedia.hintMaterials[1];
    info->translatedDisplayName = CG_TranslateWeaponName(weapDef, "display name", weapDef->szDisplayName);
    info->translatedModename = CG_TranslateWeaponName(weapDef, "mode name", weapDef->szModeName);
    info->translatedAIOverlayDescription =
        CG_TranslateWeaponName(weapDef, "AI overlay description", weapDef->szOverlayName);
}

// Which weapons the map uses: hex digits, 4 weapons each. jb_mp_s: 0x10296900
void CG_RegisterItems(int32_t localClientNum)
{
    const char *text = CG_ConfigString(CS_WEAPONS);
    const int32_t length = (int32_t)std::strlen(text);
    for (int32_t i = 1; i < MAX_WEAPONS && i / 4 < length; ++i)
    {
        const char digit = text[i / 4];
        const int32_t value = digit > '9' ? digit - 'a' + 10 : digit - '0';
        if (value & 1 << (i & 3) && i < CG_GetWeaponCount())
            CG_RegisterWeapon(localClientNum, i);
    }
}

// jb_mp_s: 0x102BDD40
void CG_FreeWeapons(int32_t localClientNum)
{
    for (int32_t i = 1; i < MAX_WEAPONS; ++i)
    {
        weaponInfo_t *info = &cg_weaponsArray[i];
        if (!info->registered)
            continue;
        Com_SafeClientDObjFree(VIEWMODEL_DOBJ_HANDLE + i, localClientNum);
        if (info->tree)
            XAnimFreeTree(info->tree, cgi.freeAnimTree);
        *info = {};
    }
}

// ---- models ----

// jb_mp_s: the loops in 0x102BE6A0 and 0x102B8B40
int32_t CG_AddWeaponAttachments(DObjModel_s *models, int32_t count, const WeaponDef *weapDef)
{
    for (int32_t i = 0; i < WEAPON_ATTACHMENT_COUNT && count < DOBJ_MAX_SUBMODELS; ++i)
    {
        if (weapDef->attachModel[i])
            models[count++] = { weapDef->attachModel[i], (uint16_t)cgi.findLowercaseString(weapDef->szAttachTag[i]), true };
    }
    if (!weapDef->rocketModel || !weapDef->szBulletTagFormat)
        return count;
    for (int32_t i = 0; i < weapDef->iClipSize && count < DOBJ_MAX_SUBMODELS; ++i)
    {
        char tag[64];
        std::snprintf(tag, sizeof(tag), weapDef->szBulletTagFormat, i + 1);
        models[count++] = { weapDef->rocketModel, (uint16_t)cgi.findLowercaseString(tag), true };
    }
    return count;
}

// A round that was shot is no longer drawn. jb_mp_s: 0x102B1320
bool CG_IsBulletShown(const WeaponDef *weapDef, int32_t index, const playerState_t *ps)
{
    const int32_t shown = ps->ammoshown[cgi.getWeaponDef(ps->weapon)->iClipIndex];
    if (index >= weapDef->iClipSize)
        return shown & 1 << (index & 31);
    // The cylinder of the revolver begins at another chamber than the others. The DLL asks for the animation type
    // "sw500"; only its weapon has this tag format.
    const bool revolver = weapDef->szBulletTagFormat && std::strstr(weapDef->szBulletTagFormat, "SW500");
    const int32_t bit = revolver ? (weapDef->iClipSize - index) % weapDef->iClipSize : weapDef->iClipSize - index - 1;
    return shown & 1 << bit;
}

// jb_mp_s: 0x1028E300
static bool CG_NVGViewModelShouldBeAttached()
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const WeaponDef *weapDef = cgi.getWeaponDef(CG_GetViewmodelWeapon(ps));
    if (ps->weaponstate == WEAPON_NIGHTVISION_WEAR)
    {
        const int32_t passed = weapDef->nightVisionWearTime - ps->weaponTime;
        return passed > 100 && passed <= weapDef->nightVisionWearTimeFadeOutEnd;
    }
    return ps->weaponstate == WEAPON_NIGHTVISION_REMOVE
        && weapDef->nightVisionRemoveTime - ps->weaponTime >= weapDef->nightVisionRemoveTimePowerDown;
}

static bool CG_IsReloadState(int32_t state)
{
    return state >= WEAPON_RELOADING && state <= WEAPON_RELOAD_END;
}

// jb_mp_s: 0x102953A0
static bool ViewmodelRocketShouldBeAttached(const WeaponDef *weapDef)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    if (!weapDef->rocketModel)
        return false;
    if (ps->ammoclip[cgi.getWeaponDef(ps->weapon)->iClipIndex])
        return true;
    return CG_IsReloadState(ps->weaponstate) && weapDef->iReloadTime - ps->weaponTime > weapDef->reloadShowRocketTime;
}

// jb_mp_s: 0x1029B650
static void ChangeViewmodelDobj(int32_t localClientNum, int32_t weapon, XModel *hands, XModel *goggles, XModel *rocket,
    XModel *knife, bool updateClientInfo)
{
    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);
    weaponInfo_t *info = &cg_weaponsArray[weapon];
    if (!weapon || !info->viewModelDObj || !weapDef->gunXModel)
        return;
    info->handModel = hands;
    info->gogglesModel = goggles;
    info->rocketModel = rocket;
    info->knifeModel = knife;
    Com_SafeClientDObjFree(VIEWMODEL_DOBJ_HANDLE + weapon, localClientNum);
    DObjModel_s models[5];
    uint32_t count = 0;
    models[count++] = { hands, 0, false };
    const char *weaponTag = cg.nextSnap->ps.unknown_114[1] <= 0 ? "tag_weapon" : "tag_weapon_right";
    models[count++] = { weapDef->gunXModel, (uint16_t)cgi.internString(weaponTag), false };
    if (goggles)
        models[count++] = { goggles, (uint16_t)cgi.internString("tag_gasmask"), false };
    if (rocket)
        models[count++] = { rocket, (uint16_t)cgi.internString("tag_flash"), false };
    if (knife)
        models[count++] = { knife, (uint16_t)cgi.internString("tag_knife_attach"), false };
    info->viewModelDObj =
        Com_ClientDObjCreate(models, count, info->tree, VIEWMODEL_DOBJ_HANDLE + weapon, localClientNum, false);
    if (updateClientInfo)
        DObjUpdateClientInfo(info->viewModelDObj, 0.05f, false);
}

// jb_mp_s: 0x1029C1C0
static void UpdateViewmodelAttachments(int32_t localClientNum, int32_t weapon)
{
    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);
    const weaponInfo_t *info = &cg_weaponsArray[weapon];
    XModel *goggles = CG_NVGViewModelShouldBeAttached() ? cgMedia.nightVisionGoggles : nullptr;
    XModel *rocket = ViewmodelRocketShouldBeAttached(weapDef) ? weapDef->rocketModel : nullptr;
    const int32_t anim = cg.predictedPlayerState.weapAnim & ~WEAP_ANIM_TOGGLE_BIT;
    XModel *knife = anim == 8 || anim == 9 ? weapDef->knifeModel : nullptr;
    if (goggles != info->gogglesModel || rocket != info->rocketModel || knife != info->knifeModel)
        ChangeViewmodelDobj(localClientNum, weapon, info->handModel, goggles, rocket, knife, false);
}

// The gloves of the player's class. jb_mp_s: 0x1029C010
void CG_UpdateHandViewmodels(int32_t localClientNum, XModel *newHands)
{
    // The weapon hangs on another tag when unknown_114[1] of the player state says so.
    static bool s_isWeaponRight; // 0x12B2C36C
    static bool s_isHeadFar = true; // 0x10576368
    const playerState_t *ps = &cg.nextSnap->ps;
    const bool isWeaponRight = ps->unknown_114[1] > 0;
    bool changes = isWeaponRight != s_isWeaponRight;
    s_isWeaponRight = isWeaponRight;
    bool isHeadFar = false;
    if (DObj_s *obj = cg_weaponsArray[ps->weapon].viewModelDObj; obj && isWeaponRight)
    {
        float head[3]{};
        CG_DObjGetWorldTagPos(&cg.viewModelPose, obj, cgi.internString("head"), head);
        const float dist = std::sqrt(Vec3DistanceSq(cg.refdef.viewModelOrigin, head));
        isHeadFar = dist > cgv.cg_viewHeadFadeDistMax.value;
        changes = changes || isHeadFar != s_isHeadFar;
        s_isHeadFar = isHeadFar;
    }
    for (int32_t i = 1; i < CG_GetWeaponCount(); ++i)
    {
        const weaponInfo_t *info = &cg_weaponsArray[i];
        if (changes || info->handModel != newHands)
        {
            ChangeViewmodelDobj(localClientNum, i, newHands, info->gogglesModel, info->rocketModel, info->knifeModel,
                isHeadFar);
        }
    }
}

// Its bones are made again: something, such as an effect that hangs on it, may have asked for them earlier in the frame,
// before the player moved and before his animations of this frame. jb_mp_s: 0x102977B0
void CG_UpdateViewModelPose(DObj_s *obj)
{
    if (obj)
        DObjClearSkel(obj);
    cpose_t *pose = &cg.viewModelPose;
    Vec3Copy(cg.viewModelAxis[3], pose->origin);
    AxisToAngles(cg.viewModelAxis, pose->angles);
}

// ---- animations of the view model ----

// How long each animation should last, by the weapon file. jb_mp_s: 0x10559900
static int32_t CG_GetWeaponAnimTime(const WeaponDef *weapDef, int32_t anim, bool *hasTime)
{
    *hasTime = true;
    switch (anim)
    {
    case WEAP_ANIM_HOLD_FIRE:
        return weapDef->iHoldFireTime;
    case WEAP_ANIM_MELEE:
        return weapDef->iMeleeTime;
    case WEAP_ANIM_MELEE2:
        return weapDef->meleeChargeTime;
    case WEAP_ANIM_RELOAD:
        return weapDef->iReloadTime;
    case WEAP_ANIM_RELOAD_EMPTY:
        return weapDef->iReloadEmptyTime;
    case WEAP_ANIM_RELOAD_START:
        return weapDef->iReloadStartTime;
    case WEAP_ANIM_RELOAD_END:
        return weapDef->iReloadEndTime;
    case WEAP_ANIM_RAISE:
        return weapDef->iRaiseTime;
    case WEAP_ANIM_FIRST_RAISE:
        return weapDef->iFirstRaiseTime;
    case WEAP_ANIM_DROP:
        return weapDef->iDropTime;
    case WEAP_ANIM_ALT_RAISE:
        return weapDef->iAltRaiseTime;
    case WEAP_ANIM_ALT_DROP:
        return weapDef->iAltDropTime;
    case WEAP_ANIM_QUICK_RAISE:
        return weapDef->quickRaiseTime;
    case WEAP_ANIM_QUICK_DROP:
        return weapDef->quickDropTime;
    case WEAP_ANIM_EMPTY_RAISE:
        return weapDef->iEmptyRaiseTime;
    case WEAP_ANIM_EMPTY_DROP:
        return weapDef->iEmptyDropTime;
    case WEAP_ANIM_SPRINT_IN:
        return weapDef->sprintInTime;
    case WEAP_ANIM_SPRINT_LOOP:
        return weapDef->sprintLoopTime;
    case WEAP_ANIM_SPRINT_OUT:
        return weapDef->sprintOutTime;
    case WEAP_ANIM_NIGHTVISION_WEAR:
        return weapDef->nightVisionWearTime;
    case WEAP_ANIM_NIGHTVISION_REMOVE:
        return weapDef->nightVisionRemoveTime;
    case WEAP_ANIM_ADS_UP:
        return weapDef->iSilencerAttachTime; // as the table has it
    case WEAP_ANIM_ADS_DOWN:
        return weapDef->iSilencerDetachTime;
    default:
        *hasTime = false;
        return 0;
    }
}

static float CG_GetWeaponAnimRate(int32_t weapon, int32_t anim)
{
    bool hasTime;
    const int32_t time = CG_GetWeaponAnimTime(cgi.getWeaponDef(weapon), anim, &hasTime);
    if (!hasTime)
        return 1.0f;
    if (!time)
        return 0.0f;
    const XAnim_s *anims = XAnimGetAnims(cg_weaponsArray[weapon].tree);
    return (float)XAnimGetLengthMsec(anims, (uint32_t)anim) / (float)time;
}

// jb_mp_s: 0x1029A9C0
static void StartWeaponAnim(int32_t weapon, DObj_s *obj, int32_t anim, float transitionTime)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    float rate = CG_GetWeaponAnimRate(weapon, anim);
    if (CG_IsReloadState(ps->weaponstate) && ps->perks & 0x200000)
    {
        const float multiplier = cgv.perk_weapReloadMultiplier.value;
        rate = multiplier == 0.0f ? 1000.0f : rate / multiplier;
    }
    for (int32_t i = 1; i < WEAP_ANIM_ADS_UP; ++i)
    {
        const bool on = i == anim;
        XAnimSetGoalWeight(obj, (uint32_t)i, on ? 1.0f : 0.0f, transitionTime, on ? rate : 1.0f, 0, on, on);
    }
}

// jb_mp_s: 0x1029A730
static void PlayADSAnim(int32_t weapon, DObj_s *obj, float weaponPosFrac, int32_t anim)
{
    if (cgv.cg_viewPersBond.enabled)
    {
        if (weaponPosFrac < 0.001f)
        {
            XAnimSetGoalWeight(obj, WEAP_ANIM_IDLE, 1.0f, 0.0f, CG_GetWeaponAnimRate(weapon, WEAP_ANIM_IDLE), 0, 1, false);
            XAnimSetGoalWeight(obj, WEAP_ANIM_ADS_UP, 0.0f, 0.0f, 0.0f, 0, 0, false);
            XAnimSetGoalWeight(obj, WEAP_ANIM_ADS_DOWN, 0.0f, 0.0f, 0.0f, 0, 0, false);
            return;
        }
        XAnimSetGoalWeight(obj, WEAP_ANIM_IDLE, 0.0f, 0.1f, 0.0f, 0, 0, false);
    }
    const bool up = anim == WEAP_ANIM_ADS_UP;
    XAnimSetGoalWeight(obj, WEAP_ANIM_ADS_UP, up ? 1.0f : 0.0f, 0.1f, 0.0f, 0, up, false);
    XAnimSetGoalWeight(obj, WEAP_ANIM_ADS_DOWN, up ? 0.0f : 1.0f, 0.1f, 0.0f, 0, !up, false);
    XAnimSetTime(obj->tree, WEAP_ANIM_ADS_UP, weaponPosFrac);
    XAnimSetTime(obj->tree, WEAP_ANIM_ADS_DOWN, 1.0f - weaponPosFrac);
}

// The animation of a playerState_t::weapAnim. jb_mp_s: 0x1029ACA8
static const int8_t weapAnimToFile[] = { WEAP_ANIM_IDLE, WEAP_ANIM_IDLE, WEAP_ANIM_FIRE, WEAP_ANIM_LASTSHOT,
    WEAP_ANIM_RECHAMBER, WEAP_ANIM_ADS_FIRE, WEAP_ANIM_ADS_LASTSHOT, WEAP_ANIM_ADS_RECHAMBER, WEAP_ANIM_MELEE,
    WEAP_ANIM_MELEE2, WEAP_ANIM_DROP, WEAP_ANIM_RAISE, WEAP_ANIM_FIRST_RAISE, WEAP_ANIM_RELOAD,
    WEAP_ANIM_RELOAD_EMPTY, WEAP_ANIM_RELOAD_START, WEAP_ANIM_RELOAD_END, WEAP_ANIM_ALT_DROP, WEAP_ANIM_ALT_RAISE,
    WEAP_ANIM_QUICK_DROP, WEAP_ANIM_QUICK_RAISE, WEAP_ANIM_EMPTY_DROP, WEAP_ANIM_EMPTY_RAISE, WEAP_ANIM_SPRINT_IN,
    WEAP_ANIM_SPRINT_LOOP, WEAP_ANIM_SPRINT_OUT, WEAP_ANIM_HOLD_FIRE, WEAP_ANIM_DETONATE, WEAP_ANIM_NIGHTVISION_WEAR,
    WEAP_ANIM_NIGHTVISION_REMOVE };

// jb_mp_s: 0x1029ABD0
static void WeaponRunXModelAnims(const playerState_t *ps, weaponInfo_t *info, int32_t weapon)
{
    DObj_s *obj = info->viewModelDObj;
    if (!obj)
        return;
    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);
    float transitionTime = 0.0f;
    if (weapDef->aimDownSight)
    {
        const bool leaves = ps->weaponstate == WEAPON_RELOADING && ps->weaponTime - weapDef->iPositionReloadTransTime > 0;
        const bool aims = ps->pm_flags & PMF_SIGHT_AIMING && !(ps->weapFlags & PWF_USING_OFFHAND);
        PlayADSAnim(weapon, obj, ps->fWeaponPosFrac, leaves || !aims ? WEAP_ANIM_ADS_DOWN : WEAP_ANIM_ADS_UP);
    }
    else if (weapDef->szXAnims[WEAP_ANIM_ADS_DOWN] && weapDef->szXAnims[WEAP_ANIM_ADS_DOWN][0])
    {
        PlayADSAnim(weapon, obj, 0.0f, WEAP_ANIM_ADS_DOWN);
    }
    if (ps->weapAnim == info->iPrevAnim && weapon == cg.prevViewmodelWeapon)
        return;
    const uint32_t anim = (uint32_t)(ps->weapAnim & ~WEAP_ANIM_TOGGLE_BIT);
    if (anim < sizeof(weapAnimToFile))
    {
        StartWeaponAnim(weapon, obj, weapAnimToFile[anim], transitionTime);
    }
    else
    {
        StartWeaponAnim(weapon, obj, WEAP_ANIM_IDLE, transitionTime);
        CG_Printf(19, "WeaponRunXModelAnims: Unknown weapon animation %i\n", ps->weapAnim & 0xFF);
    }
    info->iPrevAnim = ps->weapAnim;
    cg.prevViewmodelWeapon = weapon;
}

// jb_mp_s: 0x1029A5F0
static void ProcessWeaponNoteTracks(int32_t weapon)
{
    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);
    const XAnimNotify_s *notifies;
    const int32_t count = DObjGetClientNotifyList(&notifies);
    for (int32_t i = 0; i < count; ++i)
    {
        const char *name = notifies[i].name;
        const snd_alias_list_t *list = nullptr;
        static const char *const sounds[4] = { "noteTrackSoundA", "noteTrackSoundB", "noteTrackSoundC",
            "noteTrackSoundD" };
        for (int32_t j = 0; j < 4; ++j)
        {
            if (!_stricmp(name, sounds[j]))
                list = CG_FindSound(weapDef->noteTrackSound[j]);
        }
        if (!_stricmp(name, "NVG_on_powerup"))
            list = cgSounds.nightVisionOn;
        else if (!_stricmp(name, "NVG_off_powerdown"))
            list = cgSounds.nightVisionOff;
        if (list)
            cgi.playSound(cg.nextSnap->ps.clientNum, cg.nextSnap->ps.origin, list);
    }
}

// The view models of a dead player stand still. jb_mp_s: 0x1029AB00
static void ResetWeaponAnims(const playerState_t *ps)
{
    for (int32_t i = 1; i < CG_GetWeaponCount(); ++i)
    {
        DObj_s *obj = cg_weaponsArray[i].viewModelDObj;
        if (!obj)
            continue;
        XAnimClearTreeGoalWeights(cg_weaponsArray[i].tree, WEAP_ANIM_ROOT, 0.0f);
        XAnimSetGoalWeight(obj, WEAP_ANIM_ROOT, 1.0f, 0.0f, 1.0f, 0, 1, false);
        const bool isLoaded = ps->ammoclip[cgi.getWeaponDef(i)->iClipIndex] != 0;
        StartWeaponAnim(i, obj, isLoaded ? WEAP_ANIM_IDLE : 2, 0.0f);
    }
}

// jb_mp_s: 0x1029C300
void CG_UpdateViewWeaponAnim(int32_t localClientNum)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    if (cgv.cg_viewPersBond.enabled)
        return;
    if (ps->pm_type >= PM_DEAD)
    {
        ResetWeaponAnims(ps);
        return;
    }
    const int32_t weapon = CG_GetViewmodelWeapon(ps);
    if (weapon <= 0)
        return;
    CG_RegisterWeapon(localClientNum, weapon);
    if (!(ps->coverState.flags & COVER_IN_COVER))
    {
        UpdateViewmodelAttachments(localClientNum, weapon);
        WeaponRunXModelAnims(ps, &cg_weaponsArray[weapon], weapon);
    }
    if (cg_weaponsArray[weapon].viewModelDObj)
    {
        DObjUpdateClientInfo(cg_weaponsArray[weapon].viewModelDObj, (float)(cg.frametime * 0.001000000047497451), true);
        ProcessWeaponNoteTracks(weapon);
    }
}

// ---- drawing ----

// jb_mp_s: 0x10295450
bool CG_PlayerUsingScopedTurret()
{
    const playerState_t *ps = &cg.predictedPlayerState;
    if (!(ps->eFlags & EF_TURRET_ACTIVE) || !ps->viewlocked)
        return false;
    const int32_t weapon = CG_GetEntity(ps->viewlocked_entNum)->nextState.weapon;
    return weapon && cgi.getWeaponDef(weapon)->overlayMaterial;
}

// jb_mp_s: 0x10295080
uint32_t CG_GetFlashTag(const centity_t *cent)
{
    const uint32_t silencerTag = cgi.internString("tag_flash_s");
    const DObj_s *obj = CG_GetClientDObj(cent->nextState.number);
    uint8_t boneIndex = 0xFE;
    if (obj)
    {
        const WeaponDef *weapDef = cgi.getWeaponDef(cent->nextState.weapon);
        for (int32_t i = 0; i < obj->numModels; ++i)
        {
            if (obj->models[i] == weapDef->gunXModel)
            {
                if (DObjGetModelBoneIndex(obj, i, silencerTag, &boneIndex))
                    return silencerTag;
                break;
            }
        }
    }
    return cgi.internString("tag_flash");
}

// jb_mp_s: 0x1029BF80
static void CG_PlayMuzzleFlash(int32_t entnum, uint32_t flashTag, int32_t weapon, bool isPlayerView)
{
    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);
    const FxEffectDef *effect = isPlayerView ? weapDef->viewFlashEffect : weapDef->worldFlashEffect;
    const XModel *model = flashTag == cgi.internString("tag_flash_s") ? weapDef->attachModel[0] : nullptr;
    if (!model)
        model = weapDef->gunXModel;
    if (weapDef->weapClass == WEAPCLASS_TURRET && !model)
    {
        if (const DObj_s *obj = CG_GetClientDObj(entnum))
            model = obj->models[0];
    }
    if (effect)
        CG_PlayBoltedEffectOnModel(effect, entnum, model, flashTag);
}

// Holding the breath with a scope: its sounds, and all others get quiet. jb_mp_s: 0x1029A350, 0x10295A30
void CG_UpdateHoldBreath(int32_t localClientNum)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    auto playSound = [](const snd_alias_list_t *list) {
        cgi.playSound(cg.nextSnap->ps.clientNum, cg.nextSnap->ps.origin, list);
    };
    if (cg.holdBreathDelay > 0)
        cg.holdBreathDelay -= cg.frametime;
    if (ps->weapFlags & 4)
    {
        const float left = 1.0f - cg.holdBreathFrac;
        const float step =
            (float)(cg.frametime * 0.001000000047497451) * (float)(cgv.player_breath_snd_lerp.value * left);
        cg.holdBreathFrac = left <= 0.005f || step > left ? 1.0f : cg.holdBreathFrac + step;
        if (cg.holdBreathTime < 0)
        {
            cg.holdBreathTime = 0;
            cg.holdBreathInTime = 0;
            if (cg.holdBreathDelay <= 0)
            {
                // The heart beats are heard after this sound.
                const int32_t playbackId = cgi.playSound(cg.nextSnap->ps.clientNum, cg.nextSnap->ps.origin,
                    cgSounds.playerBreathInSound);
                cgi.getSoundLength(playbackId, &cg.holdBreathInTime);
                cg.holdBreathDelay = (int32_t)(cgv.player_breath_snd_delay.value * 1000.0);
            }
        }
        else if (cg.holdBreathTime > cg.holdBreathInTime)
        {
            playSound(cgSounds.playerHeartBeatSound);
        }
        cg.holdBreathTime += cg.frametime;
    }
    else
    {
        if (cg.holdBreathTime >= 0)
        {
            cg.holdBreathTime += cg.frametime;
            if (cg.holdBreathTime > (int32_t)(cgi.getPlayerTypeBreathHoldTime(ps->curPlayerType) * 1000.0))
            {
                playSound(cgSounds.playerBreathGaspSound);
            }
            else if (cg.holdBreathDelay <= 0)
            {
                playSound(cgSounds.playerBreathOutSound);
                cg.holdBreathDelay = (int32_t)(cgv.player_breath_snd_delay.value * 1000.0);
            }
        }
        cg.holdBreathTime = -1;
        cg.holdBreathInTime = 0;
        cg.holdBreathFrac = 0.0f;
    }
    constexpr int32_t priority = 4; // SND_BUSVOLPRIO_HOLDBREATH
    if (cg.holdBreathFrac == 0.0f)
    {
        cgi.deactivateBusVolumes(priority, 0);
        return;
    }
    float volumes[MAX_SHELLSHOCK_BUSES];
    for (int32_t i = 0; i < MAX_SHELLSHOCK_BUSES; ++i)
        volumes[i] = (float)((cgs.holdBreathParams.sound.busVolume[i] - 1.0) * cg.holdBreathFrac + 1.0);
    cgi.setBusVolumes(priority, volumes, 0);
}

// ps: the view model, else what a player in the world holds. His weapon is a part of his DObj. jb_mp_s: 0x1029D860
void CG_AddPlayerWeapon(int32_t localClientNum, const playerState_t *ps, centity_t *cent, bool draw)
{
    const entityState_t *s = &cent->nextState;
    const bool isPlayerView = CG_IsPlayerFollowed() && s->number == cg.nextSnap->ps.clientNum;
    const int32_t weapon = ps ? CG_GetViewmodelWeapon(ps) : s->weapon;
    if (weapon <= 0 || weapon >= CG_GetWeaponCount() || s->lerp.eFlags & EF_TURRET_ACTIVE)
        return;
    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);
    if (ps)
    {
        DObj_s *obj = cg_weaponsArray[weapon].viewModelDObj;
        CG_UpdateViewModelPose(obj);
        if (obj && draw)
        {
            float lightingOrigin[3] = { ps->origin[0], ps->origin[1], ps->origin[2] + ps->viewHeightCurrent };
            cgi.addLeanToPosition(lightingOrigin, ps->viewangles[1], ps->leanf, 16.0f, 20.0f);
            cgi.addDObjToScene(obj, &cg.viewModelPose, ENTITYNUM_NONE, 1, lightingOrigin, 0.0f);
            const bool nightLaser = CG_LookingThroughNightVision() && weapDef->laserSightDuringNightvision;
            if (cgv.cg_laserForceOn.enabled || nightLaser || weapDef->bLaserSight)
                CG_Laser_Add(cent, obj, &cg.viewModelPose);
        }
        if (draw)
        {
            cg.refdef.dof.viewModelStart = LerpFloat(weapDef->hipDofStart, weapDef->adsDofStart, ps->fWeaponPosFrac);
            cg.refdef.dof.viewModelEnd = LerpFloat(weapDef->hipDofEnd, weapDef->adsDofEnd, ps->fWeaponPosFrac);
        }
    }
    else if (weapDef->bLaserSight)
    {
        if (DObj_s *obj = CG_GetClientDObj(s->number))
            CG_Laser_Add(cent, obj, &cent->pose);
    }
    if (isPlayerView)
        CG_UpdateHoldBreath(localClientNum);
    if (cent->bMuzzleFlash)
    {
        cent->bMuzzleFlash = false;
        if (draw)
            CG_PlayMuzzleFlash(s->number, CG_GetFlashTag(cent), weapon, isPlayerView);
    }
}

// ---- the place of the view model ----
// With the body in the view (cg_viewPersBond) only its angles count: the shots of the player start along them.

// The way of a lean: fast at first. jb_mp_s: 0x1021A5C0
static float GetLeanFraction(float fraction)
{
    return (float)((2.0 - std::fabs(fraction)) * fraction);
}

// How far the hands move in a stance at a speed goes slowly to its new value.
static void TrackMovement(const float *wanted, float *last, float rate)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        if (last[i] == wanted[i])
            continue;
        const float seconds = (float)(cg.frametime * 0.001000000047497451);
        float step = (float)(rate * (((double)wanted[i] - last[i]) * seconds));
        if (wanted[i] > last[i])
        {
            step = std::fmax(step, (float)(seconds * 0.1000000014901161));
            last[i] = std::fmin(last[i] + step, wanted[i]);
        }
        else
        {
            step = std::fmin(step, (float)(seconds * -0.1000000014901161));
            last[i] = std::fmax(last[i] + step, wanted[i]);
        }
    }
}

// Nothing of the movement is left when the sight is half up.
static void AddMovement(const float *movement, float *result)
{
    const float ads = cg.predictedPlayerState.fWeaponPosFrac;
    if (ads < 0.5f)
        Vec3Mad(result, ads == 0.0f ? 1.0 : 1.0 - ads * 2.0, movement, result);
}

// jb_mp_s: 0x10295FC0
static void CalculateWeaponPosition_Movement(float *position)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const WeaponDef *weapDef = cgi.getWeaponDef(CG_GetViewmodelWeapon(ps));
    const uint32_t eFlags = cg.predictedPlayerEntity.nextState.lerp.eFlags;
    const float stanceSpeed = eFlags & EF_PRONE ? weapDef->fProneMoveMinSpeed
        : eFlags & EF_CROUCHING                 ? weapDef->fDuckedMoveMinSpeed
                                                : weapDef->fStandMoveMinSpeed;
    const float minSpeed = stanceSpeed + cgv.cg_gun_move_minspeed.value;
    const bool moves = cg.xyspeed > minSpeed && (float)ps->speed > minSpeed;
    const bool nightVision =
        ps->weaponstate == WEAPON_NIGHTVISION_WEAR || ps->weaponstate == WEAPON_NIGHTVISION_REMOVE;
    float wanted[3]{};
    if (moves && ps->weaponstate != WEAPON_RELOADING && !nightVision)
    {
        const float frac = std::fmin((float)(((double)cg.xyspeed - minSpeed) / ((float)ps->speed - minSpeed)), 1.0f);
        const float *move = eFlags & EF_PRONE ? weapDef->vProneMove
            : eFlags & EF_CROUCHING           ? weapDef->vDuckedMove
                                              : weapDef->vStandMove;
        wanted[0] = (move[0] + cgv.cg_gun_move_f.value) * frac;
        wanted[1] = (move[1] + cgv.cg_gun_move_r.value) * frac;
        wanted[2] = (move[2] + cgv.cg_gun_move_u.value) * frac;
    }
    const int32_t height = ps->viewHeightTarget;
    if ((height == 40 || height == 11) && (!moves || !nightVision || height != 11))
    {
        float frac = 1.0f;
        if (nightVision)
        {
            const float left = (float)ps->weaponTime / (float)weapDef->nightVisionWearTime;
            if (left >= 0.1f)
                frac = left >= 0.3f ? 0.0f : (float)(1.0 - (left - 0.1000000014901161) / 0.2000000104308128);
        }
        const float *offset = height == 40 ? weapDef->vDuckedOfs : weapDef->vProneOfs;
        wanted[0] += offset[0] * frac + cgv.cg_gun_ofs_f.value;
        wanted[1] += offset[1] * frac + cgv.cg_gun_ofs_r.value;
        wanted[2] += offset[2] * frac + cgv.cg_gun_ofs_u.value;
    }
    const float rate = ps->viewHeightCurrent == 11.0f ? weapDef->fPosProneMoveRate : weapDef->fPosMoveRate;
    TrackMovement(wanted, cg.playerEntity.vLastMoveOrg, rate + cgv.cg_gun_move_rate.value);
    AddMovement(cg.playerEntity.vLastMoveOrg, position);
}

// jb_mp_s: 0x10297810
static void CalculateWeaponPosition(float *origin)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    Vec3Clear(origin);
    if (ps->leanf != 0.0f && ps->fWeaponPosFrac < 1.0f)
    {
        const float lean = GetLeanFraction(ps->leanf);
        const float leanAngles[3] = { 0.0f, 0.0f, (float)(lean * -2.0) };
        float right[3];
        AngleVectors(leanAngles, nullptr, right, nullptr);
        Vec3Mad(origin, (1.0 - ps->fWeaponPosFrac) * lean * 1.600000023841858, right, origin);
    }
    float movement[3]{};
    CalculateWeaponPosition_Movement(movement);
    Vec3Copy(movement, cg.playerEntity.vPositionLastOrg);
    Vec3Add(origin, movement, origin);
    origin[1] -= cg.swayOffset[1];
    origin[2] += cg.swayOffset[2];
    const float local[3] = { origin[0], origin[1], origin[2] };
    Vec3Mad(cg.viewModelAxis[3], local[0], cg.viewModelAxis[0], origin);
    Vec3Mad(origin, local[1], cg.viewModelAxis[1], origin);
    Vec3Mad(origin, local[2], cg.viewModelAxis[2], origin);

    // A landing, as the view does it (0x102A1EE0)
    const int32_t sinceLanding = cg.time - cg.landTime;
    if (sinceLanding < 150)
        origin[2] = (float)(cg.landChange * 0.25 * (float)sinceLanding / 150.0 + origin[2]);
    else if (sinceLanding < 450)
        origin[2] = (float)(cg.landChange * 0.25 * (float)(450 - sinceLanding) / 300.0 + origin[2]);

    cg.gunXOfs = cg.gunYOfs = cg.gunZOfs = 0.0f;
    if (cgi.getWeaponDef(CG_GetViewmodelWeapon(ps))->aimDownSight && ps->fWeaponPosFrac != 0.0f)
    {
        cg.gunXOfs = (origin[0] - cg.refdef.vieworg[0]) * ps->fWeaponPosFrac;
        cg.gunYOfs = (origin[1] - cg.refdef.vieworg[1]) * ps->fWeaponPosFrac;
        cg.gunZOfs = (origin[2] - cg.refdef.vieworg[2]) * ps->fWeaponPosFrac;
    }
}

// jb_mp_s: 0x10295AF0
static void CalculateWeaponAngles_Movement(float *angles)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const WeaponDef *weapDef = cgi.getWeaponDef(CG_GetViewmodelWeapon(ps));
    const uint32_t eFlags = cg.predictedPlayerEntity.nextState.lerp.eFlags;
    const float stanceSpeed = eFlags & EF_PRONE ? weapDef->fProneRotMinSpeed
        : eFlags & EF_CROUCHING                 ? weapDef->fDuckedRotMinSpeed
                                                : weapDef->fStandRotMinSpeed;
    const float minSpeed = stanceSpeed + cgv.cg_gun_rot_minspeed.value;
    float wanted[3]{};
    if (cg.xyspeed > minSpeed && ps->weaponstate != WEAPON_RELOADING && ps->weaponstate != WEAPON_NIGHTVISION_WEAR
        && ps->weaponstate != WEAPON_NIGHTVISION_REMOVE)
    {
        const float frac =
            ClampFloat((float)(((double)cg.xyspeed - minSpeed) / ((float)ps->speed - minSpeed)), 0.0f, 1.0f);
        const float *rot = eFlags & EF_PRONE ? weapDef->vProneRot
            : eFlags & EF_CROUCHING          ? weapDef->vDuckedRot
                                             : weapDef->vStandRot;
        wanted[0] = (rot[0] + cgv.cg_gun_rot_p.value) * frac;
        wanted[1] = (rot[1] + cgv.cg_gun_rot_y.value) * frac;
        wanted[2] = (rot[2] + cgv.cg_gun_rot_r.value) * frac;
    }
    if (ps->fWeaponPosFrac != 0.0f)
        Vec3Scale(wanted, 1.0f - ps->fWeaponPosFrac, wanted);
    const float rate = ps->viewHeightCurrent == 11.0f ? weapDef->fPosProneRotRate : weapDef->fPosRotRate;
    TrackMovement(wanted, cg.playerEntity.vLastMoveAng, rate + cgv.cg_gun_rot_rate.value);
    AddMovement(cg.playerEntity.vLastMoveAng, angles);
}

// Also keeps whether the sight goes up or down, for the times of the zoom. jb_mp_s: 0x10296EE0
static void CalculateWeaponAngles_Base(float *angles)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const WeaponDef *weapDef = cgi.getWeaponDef(CG_GetViewmodelWeapon(ps));
    float base[3]{};
    if (weapDef->aimDownSight)
    {
        if (ps->fWeaponPosFrac == 1.0f)
            cg.playerEntity.bPositionToADS = 0;
        else if (ps->fWeaponPosFrac == 0.0f)
            cg.playerEntity.bPositionToADS = 1;
        cg.playerEntity.fLastWeaponPosFrac = ps->fWeaponPosFrac;
        base[0] = weapDef->fAdsAimPitch * ps->fWeaponPosFrac;
    }
    CalculateWeaponAngles_Movement(base);
    Vec3Copy(base, cg.playerEntity.vPositionLastAng);
    Vec3Add(angles, base, angles);
}

// The hands are never still. jb_mp_s: 0x10296680
static void CalculateWeaponAngles_Idle(float *angles)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const WeaponDef *weapDef = cgi.getWeaponDef(CG_GetViewmodelWeapon(ps));
    float amount = weapDef->fHipIdleAmount;
    float speed = weapDef->hipIdleSpeed;
    if (weapDef->aimDownSight)
    {
        // Down to nothing with the sight up: the DLL does not use the two values for it.
        amount = LerpFloat(amount, 0.0f, ps->fWeaponPosFrac);
        speed = LerpFloat(speed, 0.0f, ps->fWeaponPosFrac);
    }
    else if (amount == 0.0f)
    {
        amount = 80.0f;
        speed = 1.0f;
    }
    const uint32_t eFlags = cg.predictedPlayerEntity.nextState.lerp.eFlags;
    const float wanted = eFlags & EF_PRONE ? weapDef->fIdleProneFactor
        : eFlags & EF_CROUCHING            ? weapDef->fIdleCrouchFactor
                                           : 1.0f;
    float &factor = cg.playerEntity.fLastIdleFactor;
    if (!weapDef->overlayReticle || ps->fWeaponPosFrac == 0.0f)
    {
        const float step = (float)(cg.frametime * 0.0005000000237487257);
        if (wanted > factor)
            factor = std::fmin(factor + step, wanted);
        else if (wanted < factor)
            factor = std::fmax(factor - step, wanted);
    }
    amount *= factor;
    if (weapDef->overlayReticle)
        amount = (float)((1.0 - ps->fWeaponPosFrac) * amount);
    cg.weaponIdleTime += (int32_t)((float)cg.frametime * speed);
    const float time = (float)cg.weaponIdleTime;
    angles[2] = (float)(std::sin(time * 0.0005000000237487257) * amount * 0.009999999776482582 + angles[2]);
    angles[1] = (float)(std::sin(time * 0.000699999975040555) * amount * 0.009999999776482582 + angles[1]);
    angles[0] = (float)(std::sin(time * 0.001000000047497451) * amount * 0.009999999776482582 + angles[0]);
}

// One step of the kick of the gun in one direction. True: it has come to rest.
static bool GunRecoil_SingleAngle(float *angle, float *speed, float maxAngle, float accel, float maxSpeed, float decay,
    float staticDecay, float seconds)
{
    if (std::fabs(*angle) < 0.25f && std::fabs(*speed) < 1.0f)
    {
        *angle = 0.0f;
        *speed = 0.0f;
        return true;
    }
    *angle = (float)((double)seconds * *speed + *angle);
    if (*angle > maxAngle)
    {
        *angle = maxAngle;
        if (*speed > 0.0f)
            *speed = 0.0f;
    }
    else if (*angle < -maxAngle)
    {
        *angle = -maxAngle;
        if (*speed < 0.0f)
            *speed = 0.0f;
    }
    if (*angle > 0.0f)
        *speed = (float)(*speed - (double)seconds * accel);
    else if (*angle < 0.0f)
        *speed = (float)((double)seconds * accel + *speed);
    *speed = (float)(*speed - (double)decay * *speed * seconds);
    if (*speed > 0.0f)
        *speed = std::fmax((float)(*speed - (double)seconds * staticDecay), 0.0f);
    else
        *speed = std::fmin((float)((double)seconds * staticDecay + *speed), 0.0f);
    *speed = ClampFloat(*speed, -maxSpeed, maxSpeed);
    return false;
}

// jb_mp_s: 0x10297D70
static void CalculateWeaponAngles_GunRecoil(float *angles)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const WeaponDef *weapDef = cgi.getWeaponDef(CG_GetViewmodelWeapon(ps));
    if (!weapDef->aimDownSight)
        return;
    const float ads = ps->fWeaponPosFrac;
    const float accel = LerpFloat(weapDef->fHipGunKickAccel, weapDef->fAdsGunKickAccel, ads);
    const float maxSpeed = LerpFloat(weapDef->fHipGunKickSpeedMax, weapDef->fAdsGunKickSpeedMax, ads);
    const float decay = LerpFloat(weapDef->fHipGunKickSpeedDecay, weapDef->fAdsGunKickSpeedDecay, ads);
    const float staticDecay = LerpFloat(weapDef->fHipGunKickStaticDecay, weapDef->fAdsGunKickStaticDecay, ads);
    for (int32_t msec = cg.frametime; msec > 0; msec -= 5)
    {
        const float seconds = (float)((float)(msec < 5 ? msec : 5) * 0.001000000047497451);
        const bool pitchRests = GunRecoil_SingleAngle(&cg.vGunOffset[0], &cg.vGunSpeed[0], weapDef->fGunMaxPitch,
            accel, maxSpeed, decay, staticDecay, seconds);
        const bool yawRests = GunRecoil_SingleAngle(&cg.vGunOffset[1], &cg.vGunSpeed[1], weapDef->fGunMaxYaw, accel,
            maxSpeed, decay, staticDecay, seconds);
        if (pitchRests && yawRests)
            break;
    }
    Vec3Add(angles, cg.vGunOffset, angles);
}

// A hit pushes the gun for a moment. (in 0x10298670)
static void CalculateWeaponAngles_DamageKick(float *angles)
{
    if (!cg.damageTime)
        return;
    const float ads = cg.predictedPlayerState.fWeaponPosFrac;
    float factor = (float)(ads * 0.5 + 0.5);
    const float inTime = (float)(factor * 100.0);
    const float outTime = (float)(factor * 400.0);
    if (ads != 0.0f && cgi.getWeaponDef(CG_GetViewmodelWeapon(&cg.predictedPlayerState))->overlayReticle)
        factor = (float)((1.0 - ads * 0.75) * factor);
    const float elapsed = (float)(cg.time - cg.damageTime);
    float kick;
    if (elapsed < inTime)
    {
        kick = GetLeanFraction(elapsed / inTime);
    }
    else
    {
        const float left = (float)(1.0 - ((double)elapsed - inTime) / outTime);
        if (left <= 0.0f)
            return;
        kick = 1.0f - GetLeanFraction(1.0f - left);
    }
    kick *= factor;
    angles[0] = (float)(cg.v_dmg_pitch * kick * 0.5 + angles[0]);
    angles[1] -= cg.v_dmg_roll * kick;
    angles[2] = (float)(cg.v_dmg_roll * kick * 0.5 + angles[2]);
}

// Where the gun points: along the view until the sight goes up, then where the barrel turns. The shots and the dynamic
// crosshair follow it. jb_mp_s: 0x10297CB0
static void UpdateGunAngles(const float (*axis)[3])
{
    const playerState_t *ps = &cg.predictedPlayerState;
    float zoomFrac;
    if (!cgi.getWeaponDef(CG_GetViewmodelWeapon(ps))->aimDownSight || ps->fWeaponPosFrac == 0.0f
        || CG_GetWeaponZoomFrac(&zoomFrac) || ps->coverState.flags & COVER_IN_COVER)
    {
        cg.gunPitch = cg.refdefViewAngles[0];
        cg.gunYaw = cg.refdefViewAngles[1];
        return;
    }
    float angles[3];
    AxisToAngles(axis, angles);
    cg.gunPitch = AngleNormalize360(angles[0]);
    cg.gunYaw = AngleNormalize360(angles[1]);
}

// jb_mp_s: 0x10298670
static void CalculateWeaponAngles(float (*axis)[3])
{
    const playerState_t *ps = &cg.predictedPlayerState;
    float angles[3]{};
    if (ps->leanf != 0.0f)
        angles[2] = (float)(GetLeanFraction(ps->leanf) * -2.0);
    CalculateWeaponAngles_Base(angles);
    CalculateWeaponAngles_Idle(angles);
    if (!cgi.getWeaponDef(CG_GetViewmodelWeapon(ps))->aimDownSight)
        Vec3Sub(angles, cg.kickAngles, angles);
    CalculateWeaponAngles_DamageKick(angles);
    CalculateWeaponAngles_GunRecoil(angles);
    angles[0] = AngleSubtract(angles[0], cg.swayAngles[0]);
    angles[1] = AngleSubtract(angles[1], cg.swayAngles[1]);
    float local[3][3];
    AnglesToAxis(angles, local);
    for (int32_t i = 0; i < 3; ++i)
    {
        for (int32_t j = 0; j < 3; ++j)
        {
            axis[i][j] = (float)((double)cg.viewModelAxis[0][j] * local[i][0]
                + (double)cg.viewModelAxis[1][j] * local[i][1] + (double)cg.viewModelAxis[2][j] * local[i][2]);
        }
    }
    UpdateGunAngles(axis);
}

// jb_mp_s: 0x1029DD30
void CG_AddViewWeapon(int32_t localClientNum)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    if (ps->pm_type == PM_SPECTATOR || ps->pm_type == PM_INTERMISSION || ps->eFlags & EF_TURRET_ACTIVE)
        return;
    if (CG_GetViewmodelWeapon(ps) <= 0)
    {
        cg.gunPitch = cg.refdefViewAngles[0];
        cg.gunYaw = cg.refdefViewAngles[1];
        cg.gunXOfs = cg.gunYOfs = cg.gunZOfs = 0.0f;
        return;
    }
    float zoomFrac;
    const bool drawGun =
        cg.cubemapShot == CUBEMAPSHOT_NONE && cgv.cg_drawGun.enabled && !CG_GetWeaponZoomFrac(&zoomFrac);
    float axis[4][3];
    CalculateWeaponPosition(axis[3]);
    Vec3Mad(axis[3], cgv.cg_gun_x.value, cg.viewModelAxis[0], axis[3]);
    Vec3Mad(axis[3], cgv.cg_gun_y.value, cg.viewModelAxis[1], axis[3]);
    Vec3Mad(axis[3], cgv.cg_gun_z.value, cg.viewModelAxis[2], axis[3]);
    CalculateWeaponAngles(axis);
    if (cg.renderingThirdPerson)
        return;
    std::memcpy(cg.viewModelAxis, axis, sizeof(cg.viewModelAxis));
    CG_AddPlayerWeapon(localClientNum, ps, &cg.predictedPlayerEntity, drawGun);
}

// ---- shots ----

// jb_mp_s: 0x1029BDD0
void CG_EjectWeaponBrass(int32_t localClientNum, const entityState_t *ent, int32_t event, uint32_t shells)
{
    if (!cgv.cg_brass.enabled || ent->eType >= ET_EVENTS || !ent->weapon)
        return;
    if (ent->weapon >= CG_GetWeaponCount())
        CG_Error("CG_EjectWeaponBrass: ent->weapon >= BG_GetNumWeapons()");
    const bool isPlayerView = CG_IsPlayerFollowed() && ent->number == cg.nextSnap->ps.clientNum;
    const WeaponDef *weapDef = cgi.getWeaponDef(ent->weapon);
    const FxEffectDef *effect;
    if (weapDef->viewLastShotEjectEffect && weapDef->worldLastShotEjectEffect && event == EV_FIRE_WEAPON_LASTSHOT)
        effect = isPlayerView ? weapDef->viewLastShotEjectEffect : weapDef->worldLastShotEjectEffect;
    else
        effect = isPlayerView ? weapDef->viewShellEjectEffect : weapDef->worldShellEjectEffect;
    if (!effect)
        return;
    // A quirk of the DLL: the shells of the own gun fly out of entity 0, who is somebody else for a guest. (0x1029BEB2)
    const int32_t entnum = isPlayerView ? 0 : ent->number;
    if (!weapDef->iReloadStartEjectTime)
    {
        CG_PlayBoltedEffectOnModel(effect, entnum, weapDef->gunXModel, cgi.internString("tag_brass"));
        return;
    }
    // A revolver lets go of all its shells at once, from their chambers.
    for (int32_t i = 0; i < weapDef->iClipSize && i < 32; ++i)
    {
        if (!(shells & 1u << i) || !weapDef->szBulletTagFormat)
            continue;
        char tag[64];
        std::snprintf(tag, sizeof(tag), weapDef->szBulletTagFormat, i + 1);
        CG_PlayBoltedEffectOnModel(effect, entnum, weapDef->gunXModel, cgi.internString(tag));
    }
}

static void CG_DrawBulletImpacts(int32_t localClientNum, const centity_t *cent, const WeaponDef *weapDef,
    uint32_t flashTag, const playerState_t *ps);

// A weapon that is only what it holds, such as a rocket launcher, goes away with its last shot. The server does the
// same; here it is seen at once. jb_mp_s: 0x10299640
static void CG_DropEmptyWeapon(int32_t localClientNum)
{
    playerState_t *ps = &cg.predictedPlayerState;
    const WeaponDef *weapDef = cgi.getWeaponDef(ps->weapon);
    if (!weapDef->bClipOnly || ps->ammoclip[weapDef->iClipIndex] || ps->ammo[weapDef->iAmmoIndex]
        || weapDef->hasDetonator)
        return;
    cgi.takePlayerWeapon(ps, ps->weapon, false);
    CG_OutOfAmmoChange(localClientNum);
}

// jb_mp_s: 0x1029D4D0
void CG_FireWeapon(int32_t localClientNum, centity_t *cent, int32_t event, uint32_t tagName, uint32_t weapon,
    const playerState_t *ps)
{
    const entityState_t *s = &cent->nextState;
    if (!s->weapon)
        return;
    if (s->weapon >= CG_GetWeaponCount())
        CG_Error("CG_FireWeapon: weapon >= BG_GetNumWeapons()");
    const WeaponDef *weapDef = cgi.getWeaponDef(s->weapon);
    const bool isPlayerView = CG_IsPlayerFollowed() && s->number == cg.nextSnap->ps.clientNum;
    cent->bMuzzleFlash = true;
    if (cgv.sv_clientSideBullets.enabled)
        CG_DrawBulletImpacts(localClientNum, cent, weapDef, tagName, ps);
    if (isPlayerView)
    {
        CG_UpdateViewModelPose(cg_weaponsArray[s->weapon].viewModelDObj);
        cgi.weaponFireRecoil(&cg.predictedPlayerState, cg.vGunSpeed, cg.kickAVel);
        float zoomFrac;
        if (CG_GetWeaponZoomFrac(&zoomFrac) && cgi.usesSniperScope(&cg.predictedPlayerState))
            cent->bMuzzleFlash = false; // nothing to see of it through the scope
    }
    if (s->number < com_playerSlots && weapDef->weapClass >= WEAPCLASS_RIFLE && weapDef->weapClass <= WEAPCLASS_PISTOL)
        cgi.registerIKWeaponFire(s->number);
    if (s->eType == ET_MG42)
    {
        const bool playerUsing = ps->eFlags & EF_TURRET_ACTIVE && ps->viewlocked_entNum == s->number;
        CG_PlayMuzzleFlash(s->number, tagName, s->weapon, playerUsing);
    }
    else if (s->eType == ET_HELICOPTER)
    {
        CG_PlayMuzzleFlash(s->number, tagName, s->weapon, false);
        CG_EjectWeaponBrass(localClientNum, s, event, 0);
        CG_Unported("the turning barrel of a helicopter", 0x1029D680);
    }

    const char *sound = isPlayerView && weapDef->fireSoundPlayer ? weapDef->fireSoundPlayer : weapDef->fireSound;
    if (event == EV_FIRE_WEAPON_LASTSHOT)
    {
        if (isPlayerView && weapDef->fireLastSoundPlayer)
            sound = weapDef->fireLastSoundPlayer;
        else if (weapDef->fireLastSound)
            sound = weapDef->fireLastSound;
    }
    if (const snd_alias_list_t *list = CG_FindSound(sound))
    {
        float origin[3];
        DObj_s *obj = isPlayerView ? cg_weaponsArray[s->weapon].viewModelDObj : CG_GetClientDObj(s->number);
        const cpose_t *pose = isPlayerView ? &cg.viewModelPose : &cent->pose;
        if (!obj || !CG_DObjGetWorldTagPos(pose, obj, tagName, origin))
            cgi.evaluateTrajectory(&s->lerp.pos, cg.time, origin);
        const int32_t playbackId = cgi.playSound(s->number, origin, list);
        if (s->eType == ET_PLAYER && !weapDef->silenced)
        {
            // Shown on the compass as long as the sound lasts. Of a stream the length is not known yet: 0.
            int32_t msec;
            cgi.getSoundLength(playbackId, &msec);
            CG_CompassAddWeaponPingInfo(cent, origin, msec);
        }
    }
    const uint32_t cover = cg.predictedPlayerState.coverState.flags;
    if (!(cover & COVER_IN_COVER && cover & COVER_MODE_DASH) && !weapDef->bBoltAction
        && !weapDef->iReloadStartEjectTime)
    {
        CG_EjectWeaponBrass(localClientNum, s, event, 0);
    }
    if (isPlayerView)
        CG_DropEmptyWeapon(localClientNum);
}

// The bone of a tag in one model of the entity; without a model in all of them. jb_mp_s: 0x10421A30, 0x10421AA0
static bool CG_GetMuzzleBone(const DObj_s *obj, const XModel *model, uint32_t tagName, uint8_t *boneIndex)
{
    *boneIndex = 0xFE;
    if (!obj)
        return false;
    if (!model)
        return DObjGetBoneIndex(obj, tagName, boneIndex);
    int32_t modelIndex = -1;
    for (int32_t i = 0; i < obj->numModels && modelIndex < 0; ++i)
    {
        if (obj->models[i] == model)
            modelIndex = i;
    }
    return DObjGetModelBoneIndex(obj, modelIndex, tagName, boneIndex);
}

// Where a shot is seen to come from. jb_mp_s: 0x1029B110
bool CalcMuzzlePoint(int32_t entnum, float *muzzle, uint32_t flashTag)
{
    if (CG_IsPlayerFollowed() && entnum == cg.nextSnap->ps.clientNum)
    {
        Vec3Copy(cg.refdef.vieworg, muzzle);
        return true;
    }
    const centity_t *cent = CG_GetEntity(entnum);
    DObj_s *obj = CG_GetClientDObj(cent->nextState.number);
    uint8_t boneIndex;
    if (!CG_GetMuzzleBone(obj, cgi.getWeaponDef(cent->nextState.weapon)->gunXModel, flashTag, &boneIndex))
        return false;
    float axis[3][3];
    if (CG_DObjGetWorldBoneMatrix(&cent->pose, obj, boneIndex, axis, muzzle))
        return true;
    Vec3Copy(cent->nextState.lerp.pos.trBase, muzzle);
    if (entnum < com_playerSlots)
    {
        cgi.printDeveloper(CON_CHANNEL_PLAYERWEAP,
            CG_va("No %s in CalcMuzzlePoint on entity %d.\n", Zone_ScriptString(flashTag), entnum));
        const uint32_t eFlags = cent->nextState.lerp.eFlags;
        muzzle[2] += eFlags & EF_PRONE ? 11.0f : eFlags & EF_CROUCHING ? 40.0f : 60.0f;
    }
    return true;
}

// A bullet that passes the ears. jb_mp_s: 0x10299D90
static void CG_BulletWhizby(const float *start, const float *end)
{
    float dir[3], toView[3];
    Vec3Sub(end, start, dir);
    Vec3NormalizeTo(dir, dir);
    Vec3Sub(cg.refdef.vieworg, start, toView);
    const float along = Vec3Dot(toView, dir);
    float full[3];
    Vec3Sub(end, start, full);
    if (along < 64.0f || along + 64.0f > Vec3Dot(dir, full))
        return;
    float nearest[3];
    Vec3Mad(start, along, dir, nearest);
    if (std::sqrt(Vec3DistanceSq(nearest, cg.refdef.vieworg)) > 140.0f)
        return;
    Vec3Mad(nearest, -16.0, dir, nearest);
    if (cgSounds.bulletWhizby)
        cgi.playSound(ENTITYNUM_WORLD, nearest, cgSounds.bulletWhizby);
}

// jb_mp_s: 0x102954F0
static bool CG_ShouldDrawTracer(int32_t entnum)
{
    const float chance = cgv.cg_tracerchance.value;
    if (chance <= 0.0f || (CG_IsPlayerFollowed() && entnum == cg.nextSnap->ps.clientNum))
        return false;
    if (CG_PlayerUsingScopedTurret() && cg.predictedPlayerState.viewlocked_entNum == entnum)
        return false;
    return CG_Random() < chance;
}

static void CG_DrawBulletPath(int32_t sourceEntityNum, const float *startPos, const float *position)
{
    const centity_t *source = CG_GetEntity(sourceEntityNum);
    float muzzle[3];
    if (!CalcMuzzlePoint(sourceEntityNum, muzzle, CG_GetFlashTag(source)))
        return;
    if (source->nextState.eType == ET_GENERAL || source->nextState.eType == ET_TRIGGER)
        Vec3Copy(startPos, muzzle);
    if (CG_ShouldDrawTracer(sourceEntityNum))
        CG_SpawnTracer(muzzle, position);
    CG_BulletWhizby(muzzle, position);
}

// The other two axes of an effect, turned by chance around the first. jb_mp_s: 0x10297220
void CG_RandomRightAndUp(float (*axis)[3])
{
    const float *dir = axis[0];
    const float side[3] = { -dir[2], dir[0], -dir[1] };
    float right[3], up[3];
    Vec3Mad(side, -Vec3Dot(side, dir), dir, right);
    Vec3Cross(dir, right, up);
    const double angle = (float)(CG_Random() * 360.0) * 0.01745329238474369;
    Vec3Scale(right, std::cos(angle), axis[1]);
    Vec3Mad(axis[1], std::sin(angle), up, axis[1]);
    Vec3Normalize(axis[1]);
    Vec3Cross(dir, axis[1], axis[2]);
}

// jb_mp_s: 0x1029BCD0, 0x10299CC0
static void CG_BulletHit(int32_t sourceEntityNum, uint32_t weapon, const float *startPos, const float *position,
    const float *normal, int32_t surfType, uint32_t impactFlags)
{
    const FxEffectDef *effect;
    const snd_alias_list_t *sound;
    CG_ImpactEffectForWeapon(weapon, surfType, impactFlags, &effect, &sound);
    if (effect && !cgv.cg_blood.enabled && surfType == SURF_TYPE_FLESH)
        effect = cgMedia.fxNoBloodFleshHit;
    if (sound)
        cgi.playSound(ENTITYNUM_WORLD, position, sound);
    if (effect && (normal[0] != 0.0f || normal[1] != 0.0f || normal[2] != 0.0f))
    {
        float axis[3][3];
        Vec3Copy(normal, axis[0]);
        CG_RandomRightAndUp(axis);
        cgi.playOrientedEffect(effect, cg.oldTime, position, axis);
    }
    CG_DrawBulletPath(sourceEntityNum, startPos, position);
}

// jb_mp_s: 0x1029C270
void CG_BulletHitEvent(int32_t localClientNum, int32_t sourceEntityNum, int32_t targetEntityNum, uint32_t weapon,
    const float *startPos, const float *position, const float *normal, int32_t surfType, uint32_t impactFlags)
{
    if (cgv.sv_clientSideBullets.enabled && CG_GetEntity(targetEntityNum)->nextState.eType == ET_PLAYER)
    {
        // Through the player: an exit wound on the other side.
        float muzzle[3], dir[3];
        if (CalcMuzzlePoint(sourceEntityNum, muzzle, CG_GetFlashTag(CG_GetEntity(sourceEntityNum))))
        {
            Vec3Sub(position, muzzle, dir);
            Vec3Normalize(dir);
            CG_BulletHit(sourceEntityNum, weapon, startPos, position, dir, surfType, impactFlags | IMPACTEFFECT_EXIT);
        }
    }
    CG_BulletHit(sourceEntityNum, weapon, startPos, position, normal, surfType, impactFlags);
}

// The own player was hit: only the sound. jb_mp_s: 0x1029BC00
void CG_BulletHitClientEvent(int32_t localClientNum, int32_t sourceEntityNum, const float *startPos,
    const float *position, int32_t surfType, int32_t event)
{
    const snd_alias_list_t *sound = event == EV_BULLET_HIT_CLIENT_SMALL ? cgSounds.bulletHitSmallSound[surfType]
                                                                       : cgSounds.bulletHitLargeSound[surfType];
    if (sound)
        cgi.playSound(ENTITYNUM_WORLD, position, sound);
    CG_DrawBulletPath(sourceEntityNum, startPos, position);
}

// ---- the bullets that this client makes itself (sv_clientSideBullets) ----
// The server only tells of hits on players. All else that a shot does to see and hear is worked out here, with the
// same random numbers as on the server. g_bullet.cpp is the other side.

constexpr uint32_t BULLET_TRACE_MASK = 0x2806831;
constexpr uint32_t PERK_EXTRABP = 0x800000;

struct ClientBulletTrace
{
    trace_t trace;
    float hitPos[3];
};

// jb_mp_s: 0x10299880
static bool CG_TraceBullet(const BulletFireParams &bp, ClientBulletTrace *br)
{
    *br = {};
    cgi.traceBullet(&br->trace, bp.start, bp.end, bp.ignoreEntIndex, BULLET_TRACE_MASK);
    trace_t &trace = br->trace;
    if (trace.hitType == TRACE_HITTYPE_NONE || trace.contents & CONTENTS_SKY)
        return false;
    Vec3Lerp(bp.start, bp.end, trace.fraction, br->hitPos);
    if (trace.hitType == TRACE_HITTYPE_ENTITY && trace.hitId != ENTITYNUM_WORLD)
    {
        const int32_t eType = CG_GetEntity(trace.hitId)->nextState.eType;
        if ((eType == ET_PLAYER || eType == ET_PLAYER_CORPSE) && !trace.surfaceFlags)
            trace.surfaceFlags = (uint32_t)SURF_TYPE_FLESH << SURF_TYPE_SHIFT;
    }
    return true;
}

// The server tells of hits on players. jb_mp_s: 0x1029C3D0
static void CG_ClientBulletImpact(int32_t localClientNum, const centity_t *cent, const BulletFireParams &bp,
    const ClientBulletTrace &br, const float *normal, uint32_t impactFlags)
{
    const int32_t target = br.trace.hitType == TRACE_HITTYPE_ENTITY ? br.trace.hitId : ENTITYNUM_WORLD;
    if (cgv.sv_clientSideBullets.enabled && CG_GetEntity(target)->nextState.eType == ET_PLAYER)
        return;
    CG_BulletHitEvent(localClientNum, cent->nextState.number, target, cent->nextState.weapon, bp.start, br.hitPos,
        normal, SURF_TYPEINDEX(br.trace.surfaceFlags), impactFlags);
}

// One bullet. jb_mp_s: 0x1029C450
static void CG_FireClientBullet(int32_t localClientNum, const centity_t *cent, const WeaponDef *weapDef,
    BulletFireParams &bp, const float *muzzle, bool drawTracer)
{
    const bool isBullet = weapDef->weapType == WEAPTYPE_BULLET;
    ClientBulletTrace br;
    const bool hit = CG_TraceBullet(bp, &br);
    if (drawTracer && isBullet)
        CG_SpawnTracer(muzzle, hit ? br.hitPos : bp.end);
    if (!hit)
        return;
    if (isBullet)
        CG_ClientBulletImpact(localClientNum, cent, bp, br, br.trace.normal, 0);
    if (!cgv.com_bullet_penetrationEnabled.enabled || weapDef->penetrateType == PENETRATE_TYPE_NONE
        || br.trace.startsolid)
        return;

    // Through walls, as Bullet_FirePenetrate on the server
    const float minFxDistSq = cgv.bullet_penetrationMinFxDist.value * cgv.bullet_penetrationMinFxDist.value;
    float maxDepth = 1.0f;
    if (cent->nextState.eType == ET_PLAYER && cg.nextSnap->clients[cent->nextState.clientNum].perks & PERK_EXTRABP)
        maxDepth = cgv.perk_bulletPenetrationMultiplier.value;
    if (maxDepth <= 0.0f)
        return;
    for (int32_t i = 0; i < 10; ++i)
    {
        float lastHitPos[3];
        Vec3Copy(br.hitPos, lastHitPos);
        if (!cgi.advanceTrace(&bp, br.trace, br.hitPos, 0.135f))
            return;
        const bool traceHit = CG_TraceBullet(bp, &br);

        // Back again, to see how thick it was.
        BulletFireParams revBp = bp;
        Vec3Scale(bp.dir, -1.0f, revBp.dir);
        Vec3Copy(bp.end, revBp.start);
        Vec3Mad(lastHitPos, 0.01, revBp.dir, revBp.end);
        ClientBulletTrace revBr = br;
        Vec3Scale(br.trace.normal, -1.0f, revBr.trace.normal);
        if (traceHit)
            cgi.advanceTrace(&revBp, revBr.trace, revBr.hitPos, 0.01f);
        const bool revTraceHit = CG_TraceBullet(revBp, &revBr);
        const bool allSolid = (revTraceHit && revBr.trace.allsolid) || (br.trace.startsolid && revBr.trace.startsolid);

        const auto impact = [&] {
            CG_ClientBulletImpact(localClientNum, cent, bp, br, br.trace.normal, 0);
            cgi.bulletHitDynEntities(localClientNum, cent->nextState.number, bp.start, br.hitPos, weapDef->damage);
        };
        if (!revTraceHit && !allSolid)
        {
            if (!traceHit)
                return;
            if (!br.trace.allsolid && isBullet && Vec3DistanceSq(lastHitPos, br.hitPos) > minFxDistSq)
                impact();
            continue;
        }
        const float depth = std::sqrt(allSolid ? Vec3DistanceSq(revBp.end, revBp.start)
                                               : Vec3DistanceSq(lastHitPos, revBr.hitPos));
        bp.damageMultiplier -= std::fmax(depth, 1.0f) / maxDepth;
        if (bp.damageMultiplier <= 0.0f)
            return;
        if (!allSolid && isBullet && Vec3DistanceSq(revBr.hitPos, br.hitPos) > minFxDistSq)
        {
            if (!traceHit || !(br.trace.surfaceFlags & SURF_SKY))
                CG_ClientBulletImpact(localClientNum, cent, revBp, revBr, bp.dir, IMPACTEFFECT_EXIT);
            if (traceHit)
                impact();
        }
        if (!traceHit)
            return;
    }
}

// Where a player's shots start for the server. jb_mp_s: 0x1029B420
static void CG_GetPlayerViewOrigin(const playerState_t *ps, float *origin)
{
    if (ps->eFlags & EF_TURRET_ACTIVE)
    {
        const centity_t *turret = CG_GetEntity(ps->viewlocked_entNum);
        DObj_s *obj = CG_GetClientDObj(turret->nextState.number);
        if (!obj)
            CG_Error(CG_va("CG_GetPlayerViewOrigin: Unable to get DObj for turret entity %i", turret->nextState.number));
        if (!CG_DObjGetWorldTagPos(&turret->pose, obj, cgi.internString("tag_player"), origin))
            CG_Error("CG_GetPlayerViewOrigin: Couldn't find [tag_player] on turret");
        return;
    }
    DObj_s *const obj = CG_GetClientDObj(ps->clientNum);
    if (obj && cgv.cg_viewPersBond.enabled)
    {
        const bool isPlayerView = CG_IsPlayerFollowed() && ps->clientNum == cg.nextSnap->ps.clientNum;
        if (ps->coverState.flags & COVER_IN_COVER && isPlayerView)
        {
            float right[3], base[3];
            Vec3Scale(cg.refdef.viewaxis[1], -1.0f, right);
            cgi.getCoverCameraPos(ps, cg.refdef.viewaxis[0], right, cg.refdef.viewaxis[2], origin, base);
            return;
        }
        const centity_t *cent = isPlayerView ? &cg.predictedPlayerEntity : CG_GetEntity(ps->clientNum);
        if (CG_DObjGetWorldTagPos(&cent->pose, obj, cgi.internString("tag_camera"), origin))
            return;
    }
    Vec3Copy(ps->origin, origin);
    origin[2] += ps->viewHeightCurrent;
    cgi.addLeanToPosition(origin, ps->viewangles[1], ps->leanf, 16.0f, 20.0f);
}

// The end of the barrel, in the model or in all models of the entity
static bool CG_GetMuzzle(const centity_t *cent, const XModel *model, uint32_t flashTag, float *origin, float (*axis)[3])
{
    const int32_t number = cent->nextState.number;
    DObj_s *const obj = CG_GetClientDObj(number);
    uint8_t boneIndex;
    if (!CG_GetMuzzleBone(obj, model, flashTag, &boneIndex))
        return false;
    if (CG_IsPlayerFollowed() && number == cg.nextSnap->ps.clientNum)
        cent = &cg.predictedPlayerEntity;
    return CG_DObjGetWorldBoneMatrix(&cent->pose, obj, boneIndex, axis, origin);
}

// All that a shot does in the world. jb_mp_s: 0x1029CC90
static void CG_DrawBulletImpacts(int32_t localClientNum, const centity_t *cent, const WeaponDef *weapDef,
    uint32_t flashTag, const playerState_t *ps)
{
    const entityState_t &s = cent->nextState;
    float start[3], muzzle[3], axis[3][3], forward[3], right[3], up[3];
    float minSpread, maxSpread, fraction;
    uint32_t cover = 0;
    bool aims = false, drawTracer = false;
    if (CG_IsPlayerFollowed() && s.number == cg.nextSnap->ps.clientNum)
    {
        cover = ps->coverState.flags;
        fraction = (float)(cg.lastFrame.aimSpreadScale / 255.0);
        cgi.getSpreadForWeapon(ps, weapDef, &minSpread, &maxSpread);
        CG_GetPlayerViewOrigin(ps, start);
        aims = ps->fWeaponPosFrac == 1.0f;
        const float angles[3] = { cg.gunPitch, cg.gunYaw, 0.0f };
        AngleVectors(angles, forward, right, up);
        if (!CG_GetMuzzle(cent, weapDef->gunXModel, flashTag, muzzle, axis))
            return;
        if (!cgv.cg_viewPersBond.enabled && cg.renderingThirdPerson)
            Vec3Copy(start, muzzle);
        drawTracer = cgv.cg_firstPersonTracerChance.value * 32768.0 > (float)std::rand();
    }
    else if (s.eType == ET_PLAYER)
    {
        const clientInfo_t &ci = cg.bgs.clientinfo[s.clientNum];
        cover = cent->currentState.u.player.coverStateFlags;
        const bool inCover = cover & COVER_IN_COVER;
        const bool crouches = !inCover && cgi.isCrouchingAnim((int16_t)s.un3.player.torsoAnim);
        minSpread = inCover ? weapDef->fHipSpreadCoverMin
            : crouches      ? weapDef->fHipSpreadDuckedMin
                            : weapDef->fHipSpreadStandMin;
        maxSpread = inCover ? weapDef->hipSpreadCoverMax
            : crouches      ? weapDef->hipSpreadDuckedMax
                            : weapDef->hipSpreadStandMax;
        aims = cgi.isWalkingAnim((int16_t)s.un3.player.torsoAnim); // so the DLL
        float velocity[3];
        Vec3Sub(s.lerp.pos.trBase, cent->currentState.pos.trBase, velocity);
        if (const int32_t msec = cg.nextSnap->serverTime - cg.snap->serverTime)
            Vec3Scale(velocity, 1000.0f / (float)msec, velocity);
        fraction = (float)(std::min(Vec3Length(velocity), 255.0f) / 255.0);
        if (!CG_GetMuzzle(cent, weapDef->gunXModel, flashTag, muzzle, axis))
            return;
        Vec3Copy(muzzle, start);
        AngleVectors(ci.playerAngles, forward, right, up);
    }
    else if (s.eType == ET_MG42 || s.eType == ET_HELICOPTER || s.eType == ET_VEHICLE)
    {
        const bool isTurret = s.eType == ET_MG42;
        minSpread = maxSpread = isTurret ? weapDef->playerSpread : weapDef->fAdsSpread;
        fraction = isTurret ? 1.0f : 0.0f;
        if (!CG_GetMuzzle(cent, isTurret ? weapDef->gunXModel : nullptr, flashTag, muzzle, axis))
            return;
        Vec3Copy(muzzle, start);
        Vec3Copy(axis[0], forward);
        Vec3Copy(axis[1], right);
        Vec3Copy(axis[2], up);
    }
    else
    {
        CG_PrintError(CON_CHANNEL_CLIENT, "Unknown eType %i in CG_DrawBulletImpacts()\n", s.eType);
        return;
    }

    // unknown_7A4 is the least spread in cover: aimed, and from the hip
    float least = minSpread;
    if (cover & COVER_IN_COVER)
    {
        if (cover & COVER_BLIND_FIRE)
            least = weapDef->unknown_7A4[1];
        else if (aims)
            least = weapDef->unknown_7A4[0];
    }
    else if (aims)
    {
        least = weapDef->fAdsSpread;
    }
    const float spread = LerpFloat(least, maxSpread, fraction);

    const bool isShotgun = weapDef->weapClass == WEAPCLASS_SPREAD;
    const float range = isShotgun ? weapDef->fMinDamageRange : 8192.0f;
    const int32_t shotCount = isShotgun ? weapDef->shotCount : 1;
    for (int32_t shot = 0; shot < shotCount; ++shot)
    {
        BulletFireParams bp{};
        bp.weaponEntIndex = ENTITYNUM_WORLD;
        bp.ignoreEntIndex = s.number;
        bp.damageMultiplier = 1.0f;
        Vec3Copy(start, bp.origStart);
        Vec3Copy(start, bp.start);
        cgi.setBulletEndpos(&bp, ps->commandTime + shot, spread, forward, right, up, range);
        CG_FireClientBullet(localClientNum, cent, weapDef, bp, muzzle, drawTracer);
    }
}

// ---- choosing a weapon ----

bool CG_PlayerHasWeapon(uint32_t weapon)
{
    return cg.predictedPlayerState.weapons[weapon >> 5] & 1u << (weapon & 31);
}

bool CG_WeaponHasAmmo(const WeaponDef *weapDef)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    return ps->ammo[weapDef->iAmmoIndex] + ps->ammoclip[weapDef->iClipIndex] != 0;
}

static bool CG_IsPrimary(const WeaponDef *weapDef)
{
    return weapDef->inventoryType == WEAPINVENTORY_PRIMARY || weapDef->inventoryType == WEAPINVENTORY_SIDEARM
        || weapDef->inventoryType == WEAPINVENTORY_POWER;
}

// The weapon itself, or the one that it is another mode of. 0: neither is a gun to carry. jb_mp_s: 0x10294C10
static uint32_t CG_GetPrimaryOfWeapon(uint32_t weapon)
{
    if (!weapon)
        return 0;
    const WeaponDef *weapDef = cgi.getWeaponDef((int32_t)weapon);
    if (CG_IsPrimary(weapDef))
        return weapon;
    const uint32_t alt = (uint32_t)weapDef->altWeaponIndex;
    return CG_IsPrimary(cgi.getWeaponDef((int32_t)alt)) ? alt : 0;
}

// An alternate mode without its weapon is put away. jb_mp_s: 0x10299050
static bool CG_ValidateAltWeapon(int32_t localClientNum, const WeaponDef *weapDef)
{
    if (CG_PlayerHasWeapon((uint32_t)weapDef->altWeaponIndex))
        return true;
    CG_PrintError(CON_CHANNEL_PLAYERWEAP, "Player is holding alt-mode weapon \"%s\", but does not posses it's original, \"%s\".\n",
        weapDef->szDisplayName, weapDef->szAltWeaponName);
    CG_SelectWeaponIndex(localClientNum, 0);
    return false;
}

// jb_mp_s: 0x102970B0
void CG_SelectWeaponIndex(int32_t localClientNum, uint32_t weapon)
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const WeaponDef *weapDef = cgi.getWeaponDef((int32_t)weapon);
    const bool isPhone = weapDef->weapClass == WEAPCLASS_PHONE;
    if (ps->weaponstate >= WEAPON_OFFHAND_INIT && ps->weaponstate <= WEAPON_OFFHAND_END)
        return;
    const bool isAltMode = weapon && weapon == cgi.getWeaponDef((int32_t)cg.weaponSelect)->altWeaponIndex;
    cg.weaponSelectTime = cg.time;
    if (cg.weaponSelect == weapon)
        return;
    if (!isPhone && weapDef->weapClass != WEAPCLASS_TASER)
        cg.unknown_58B04 = 0;
    // No phone in cover and at a turret.
    if (isPhone
        && (ps->coverState.flags & COVER_IN_COVER || cg.predictedPlayerEntity.currentState.eFlags & EF_TURRET_ACTIVE))
    {
        return;
    }
    const uint32_t primary = CG_GetPrimaryOfWeapon(weapon);
    if (primary && primary != cg.weaponLatestPrimaryIdx)
    {
        const WeaponDef *latest = cgi.getWeaponDef((int32_t)cg.weaponLatestPrimaryIdx);
        if (latest->weapClass == WEAPCLASS_PHONE)
        {
            cgi.setDvar("hud_phoneMap", "0");
            cgi.setDvar("hud_phoneObjectives", "0");
        }
        if (latest->weapClass != WEAPCLASS_TASER && latest->weapClass != WEAPCLASS_PHONE)
            cg.weaponBeforePhone = (int32_t)cg.weaponLatestPrimaryIdx;
    }
    if (primary)
        cg.weaponLatestPrimaryIdx = primary;
    cg.weaponSelect = weapon;
    CG_MenuShowNotify(localClientNum, MENU_SHOW_AMMO);
    // Of a weapon and its silenced version the one that was used last comes up again.
    if (weapDef->silencerWeaponIndex)
    {
        cg.weaponWasSelected[weapDef->silencerWeaponIndex] = true;
        cg.weaponWasSelected[weapon] = false;
    }
    if (!isAltMode)
        cgi.resetAds();
}

// The next weapon that is not an item, an alternate mode or a gadget. jb_mp_s: 0x102990E0, 0x10299050
bool CG_CycleWeapPrimary(int32_t localClientNum, bool cycleForward, bool skipEmpties, int32_t type)
{
    if (!cg.nextSnap || !(cg.nextSnap->ps.otherFlags & 4) || cg.predictedPlayerState.pm_type == PM_UNKNOWN_7)
        return false;
    const uint32_t count = (uint32_t)CG_GetWeaponCount() - 1; // the last one
    if (count < 1)
        return false;
    const WeaponDef *const current = cgi.getWeaponDef((int32_t)cg.weaponSelect);
    if (current->inventoryType == WEAPINVENTORY_ALTMODE)
    {
        if (!CG_ValidateAltWeapon(localClientNum, current))
            return false;
        CG_SelectWeaponIndex(localClientNum, (uint32_t)current->altWeaponIndex);
        return true;
    }
    // From a grenade or an item back to the gun
    if ((current->inventoryType == WEAPINVENTORY_OFFHAND || current->inventoryType == WEAPINVENTORY_ITEM)
        && cg.weaponLatestPrimaryIdx && CG_PlayerHasWeapon(cg.weaponLatestPrimaryIdx))
    {
        CG_SelectWeaponIndex(localClientNum, cg.weaponLatestPrimaryIdx);
        return true;
    }
    const uint32_t start = cg.weaponSelect ? cg.weaponSelect : 1;
    for (uint32_t i = (start - 1 + (cycleForward ? 1 : count - 1)) % count + 1; i != start;
         i = (i - 1 + (cycleForward ? 1 : count - 1)) % count + 1)
    {
        const WeaponDef *weapDef = cgi.getWeaponDef((int32_t)i);
        if (!CG_PlayerHasWeapon(i) || (skipEmpties && !CG_WeaponHasAmmo(weapDef)))
            continue;
        const weapInventoryType_t inventory = weapDef->inventoryType;
        if (type < WEAPINVENTORYCOUNT && inventory != type)
            continue;
        if (inventory == WEAPINVENTORY_ALTMODE || inventory == WEAPINVENTORY_ITEM || inventory == WEAPINVENTORY_OFFHAND)
            continue;
        if (weapDef->weapClass == WEAPCLASS_UNARMED || weapDef->weapClass == WEAPCLASS_PHONE
            || weapDef->weapClass == WEAPCLASS_TASER || cg.weaponWasSelected[i])
        {
            continue;
        }
        if (weapDef->szDisplayName && !std::strcmp(weapDef->szDisplayName, "WEAPON_DEFAULTWEAPON"))
            continue;
        CG_SelectWeaponIndex(localClientNum, i);
        return true;
    }
    if (cgi.getWeaponDef((int32_t)start)->weapClass == WEAPCLASS_PHONE)
    {
        cg.weaponSelect = 0;
        CG_SelectWeaponIndex(localClientNum, 0);
    }
    else if (!CG_PlayerHasWeapon(cg.weaponSelect))
    {
        CG_SelectWeaponIndex(localClientNum, 0);
    }
    return false;
}

// jb_mp_s: 0x10299340
void CG_OutOfAmmoChange(int32_t localClientNum)
{
    if (!cg.nextSnap)
        return;
    const WeaponDef *weapDef = cgi.getWeaponDef(cg.predictedPlayerState.weapon);
    if (weapDef->cancelAutoHolsterWhenEmpty)
        return;
    const uint32_t alt = weapDef->altWeaponIndex;
    const bool isAltMode = weapDef->inventoryType == WEAPINVENTORY_ALTMODE;
    if (isAltMode && !CG_ValidateAltWeapon(localClientNum, weapDef))
        return;
    if (isAltMode && CG_WeaponHasAmmo(cgi.getWeaponDef((int32_t)alt)))
        CG_SelectWeaponIndex(localClientNum, alt);
    else if (!CG_CycleWeapPrimary(localClientNum, true, true, WEAPINVENTORYCOUNT) && isAltMode)
        CG_SelectWeaponIndex(localClientNum, alt);
}

// jb_mp_s: 0x10295670
bool CG_CycleWeapOffhand(int32_t localClientNum, bool forward, bool withAmmoOnly)
{
    playerState_t *ps = &cg.predictedPlayerState;
    if (!cg.nextSnap || !(cg.nextSnap->ps.otherFlags & 4) || ps->pm_type == PM_UNKNOWN_7)
        return false;
    const uint32_t count = (uint32_t)CG_GetWeaponCount() - 1;
    if (count < 1)
        return false;
    const uint32_t start = cg.equippedOffHand ? (uint32_t)cg.equippedOffHand : 1;
    const uint32_t step = forward ? 1 : count - 1;
    for (uint32_t i = (start - 1 + step) % count + 1; i != start; i = (i - 1 + step) % count + 1)
    {
        const WeaponDef *weapDef = cgi.getWeaponDef((int32_t)i);
        if (!CG_PlayerHasWeapon(i) || weapDef->inventoryType != WEAPINVENTORY_OFFHAND
            || (withAmmoOnly && !CG_WeaponHasAmmo(weapDef)))
        {
            continue;
        }
        const int32_t slot = ps->eventSequence & (MAX_EVENTS - 1);
        ps->events[slot] = EV_SWITCH_OFFHAND;
        ps->eventParms[slot] = (uint8_t)i;
        ps->eventSequence = (uint8_t)(ps->eventSequence + 1);
        ps->offHandIndex = (int32_t)i;
        cg.equippedOffHand = (int32_t)i;
        return true;
    }
    return false;
}

// jb_mp_s: 0x102859A0
void CG_SetEquippedOffHand(int32_t localClientNum, int32_t weapon)
{
    cg.equippedOffHand = weapon;
    CG_MenuShowNotify(localClientNum, MENU_SHOW_OFFHAND);
}

// Another kind of grenade when the selected one is used up. jb_mp_s: 0x10285A50
void CG_SelectAvailableOffHand(int32_t localClientNum)
{
    if (!cg.equippedOffHand)
        return;
    if (const int32_t weapon = cgi.getFirstAvailableOffhand(&cg.predictedPlayerState))
        CG_SetEquippedOffHand(localClientNum, weapon);
}

// The throw of a grenade is heard at the hand. jb_mp_s: 0x10285D60
void CG_UseOffHand(int32_t localClientNum, const centity_t *cent, uint32_t weapon)
{
    const snd_alias_list_t *list = CG_FindSound(cgi.getWeaponDef((int32_t)weapon)->fireSound);
    if (!list)
        return;
    const int32_t entnum = cent->nextState.number;
    const bool isPlayer = entnum == cg.nextSnap->ps.clientNum;
    DObj_s *obj = isPlayer ? cg_weaponsArray[weapon].viewModelDObj : CG_GetClientDObj(entnum);
    if (isPlayer)
        CG_UpdateViewModelPose(obj);
    float origin[3];
    if (!obj || !CG_DObjGetWorldTagPos(isPlayer ? &cg.viewModelPose : &cent->pose, obj, cgi.internString("tag_flash"), origin))
        cgi.evaluateTrajectory(&cent->nextState.lerp.pos, cg.time, origin);
    cgi.playSound(entnum, origin, list);
}

// Puts the phone away. jb_mp_s: 0x102997F0
void CG_AbortPhoneMode(int32_t localClientNum)
{
    // The modes 1, 2, 3, 6 and 7, when an action slot asked for them
    const int32_t mode = cg.phoneModeState;
    if (!((mode >= 1 && mode <= 3) || mode == 6 || mode == 7) || cg.phoneActionSlot != mode)
        return;
    if (cg.unknown_58B04)
        CG_SelectWeaponIndex(localClientNum, (uint32_t)cgi.getWeaponIndexForName("taser_mp"));
    else if (CG_PlayerHasWeapon((uint32_t)cg.weaponBeforePhone))
        CG_SelectWeaponIndex(localClientNum, (uint32_t)cg.weaponBeforePhone);
    else
        CG_CycleWeapPrimary(localClientNum, true, false, WEAPINVENTORYCOUNT);
}

} // namespace qos
