// Vision sets: the colour, glow and depth of field settings of a map, of night vision and of effects of the game
// scripts. cgame/cg_visionsets.cpp of the original.

#include "cg_local.h"
#include "cg_text.h"

#include "database/zone/load_menu.h"
#include "database/zone/zone_registry.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace qos
{

enum visionFieldType_t : int32_t
{
    VISION_BOOL = 0,
    VISION_FLOAT = 1,
    VISION_VEC3 = 2,
    VISION_VEC4 = 3,
};

struct visField_t
{
    const char *name;
    int32_t offset;
    visionFieldType_t fieldType;
};

#define VISION_FIELD(name, member, type) { name, (int32_t)offsetof(visionSetVars_t, member), type }

// jb_mp_s: 0x105596B8
static const visField_t visionDefFields[] = {
    VISION_FIELD("r_glow", glowEnabled, VISION_BOOL),
    VISION_FIELD("r_glowBloomCutoff", glowBloomCutoff, VISION_FLOAT),
    VISION_FIELD("r_glowBloomDesaturation", glowBloomDesaturation, VISION_FLOAT),
    VISION_FIELD("r_glowBloomIntensity0", glowBloomIntensity0, VISION_FLOAT),
    VISION_FIELD("r_glowRadius0", glowRadius0, VISION_FLOAT),
    VISION_FIELD("r_filmEnable", filmEnabled, VISION_BOOL),
    VISION_FIELD("r_filmColorTemp", filmColorTemp, VISION_FLOAT),
    VISION_FIELD("r_filmHue", filmHue, VISION_FLOAT),
    VISION_FIELD("r_filmSaturation", filmSaturation, VISION_FLOAT),
    VISION_FIELD("r_filmBrightness", filmBrightness, VISION_FLOAT),
    VISION_FIELD("r_filmContrast", filmContrast, VISION_FLOAT),
    VISION_FIELD("r_filmInvert", filmInvert, VISION_BOOL),
    VISION_FIELD("r_filmBlackLevel", filmBlackLevel, VISION_VEC3),
    VISION_FIELD("r_filmWhiteLevel", filmWhiteLevel, VISION_VEC3),
    VISION_FIELD("r_filmTintDLRange", filmTintDLRange, VISION_VEC4),
    VISION_FIELD("r_filmLightTint", filmLightTint, VISION_VEC3),
    VISION_FIELD("r_filmMiddleTint", filmMidTint, VISION_VEC3),
    VISION_FIELD("r_filmDarkTint", filmDarkTint, VISION_VEC3),
    VISION_FIELD("r_dof_enable", dofEnabled, VISION_BOOL),
    VISION_FIELD("r_dof_nearBlur", dofNearBlur, VISION_FLOAT),
    VISION_FIELD("r_dof_farBlur", dofFarBlur, VISION_FLOAT),
    VISION_FIELD("r_dof_nearStart", dofNearStart, VISION_FLOAT),
    VISION_FIELD("r_dof_nearEnd", dofNearEnd, VISION_FLOAT),
    VISION_FIELD("r_dof_farStart", dofFarStart, VISION_FLOAT),
    VISION_FIELD("r_dof_farEnd", dofFarEnd, VISION_FLOAT),
    VISION_FIELD("r_reviveFX_enable", reviveEnabled, VISION_BOOL),
    VISION_FIELD("r_reviveFX_contrastEdge", reviveContrastEdge, VISION_FLOAT),
    VISION_FIELD("r_reviveFX_brightnessEdge", reviveBrightnessEdge, VISION_FLOAT),
    VISION_FIELD("r_reviveFX_desaturationEdge", reviveDesaturationEdge, VISION_FLOAT),
    VISION_FIELD("r_reviveFX_darkTintEdge", reviveDarkTintEdge, VISION_VEC3),
    VISION_FIELD("r_reviveFX_lightTintEdge", reviveLightTintEdge, VISION_VEC3),
    VISION_FIELD("r_reviveFX_blurRadiusEdge", reviveBlurRadiusEdge, VISION_FLOAT),
    VISION_FIELD("r_reviveFX_contrastCenter", reviveContrastCenter, VISION_FLOAT),
    VISION_FIELD("r_reviveFX_brightnessCenter", reviveBrightnessCenter, VISION_FLOAT),
    VISION_FIELD("r_reviveFX_desaturationCenter", reviveDesaturationCenter, VISION_FLOAT),
    VISION_FIELD("r_reviveFX_darkTintCenter", reviveDarkTintCenter, VISION_VEC3),
    VISION_FIELD("r_reviveFX_lightTintCenter", reviveLightTintCenter, VISION_VEC3),
    VISION_FIELD("r_reviveFX_highThreshold", reviveHighThreshold, VISION_FLOAT),
    VISION_FIELD("r_reviveFX_lowThreshold", reviveLowThreshold, VISION_FLOAT),
    VISION_FIELD("r_glow2", glow2Enabled, VISION_BOOL),
    VISION_FIELD("r_glowBloomCutoff2", glow2BloomCutoff, VISION_FLOAT),
    VISION_FIELD("r_glowBloomDesaturation2", glow2BloomDesaturation, VISION_FLOAT),
    VISION_FIELD("r_glowBloomIntensity2", glow2BloomIntensity, VISION_FLOAT),
    VISION_FIELD("r_glowRadius2", glow2Radius, VISION_FLOAT),
    VISION_FIELD("r_rayExpansion2", rayExpansion, VISION_FLOAT),
    VISION_FIELD("r_rayIntensity2", rayIntensity, VISION_FLOAT),
    VISION_FIELD("r_rayFalloff2", rayFalloff, VISION_FLOAT),
    VISION_FIELD("r_godraysColorTint", godraysColorTint, VISION_VEC3),
};
#undef VISION_FIELD
constexpr int32_t VISION_FIELD_COUNT = (int32_t)(sizeof(visionDefFields) / sizeof(visionDefFields[0]));
static_assert(VISION_FIELD_COUNT == 48);
static_assert(offsetof(visionSetVars_t, reviveEnabled) == 152);
static_assert(offsetof(visionSetVars_t, godraysColorTint) == 272);

static float *VisionFieldFloats(visionSetVars_t *vars, const visField_t &field)
{
    return (float *)((uint8_t *)vars + field.offset);
}
static const float *VisionFieldFloats(const visionSetVars_t *vars, const visField_t &field)
{
    return (const float *)((const uint8_t *)vars + field.offset);
}
static int32_t VisionFieldFloatCount(const visField_t &field)
{
    return field.fieldType == VISION_VEC4 ? 4 : field.fieldType == VISION_VEC3 ? 3 : 1;
}

// jb_mp_s: 0x1028E470
static bool ApplyTokenToField(const char *token, const visField_t &field, visionSetVars_t *settings)
{
    if (field.fieldType == VISION_BOOL)
    {
        int32_t value;
        if (sscanf_s(token, "%i", &value) != 1)
            return false;
        *((uint8_t *)settings + field.offset) = value != 0;
        return true;
    }
    float v[4]{};
    const int32_t count = VisionFieldFloatCount(field);
    if (sscanf_s(token, "%f %f %f %f", &v[0], &v[1], &v[2], &v[3]) < count)
        return false;
    std::memcpy(VisionFieldFloats(settings, field), v, count * sizeof(float));
    return true;
}

// jb_mp_s: 0x1028EAE0
static bool LoadVisionSettingsFromBuffer(const char *buffer, const char *filename, visionSetVars_t *settings)
{
    bool wasRead[VISION_FIELD_COUNT]{};
    const char *text = buffer;
    while (true)
    {
        char name[MAX_TOKEN_SIZE];
        std::strcpy(name, CG_ParseToken(&text));
        if (!name[0])
            return true;
        int32_t field = 0;
        while (field < VISION_FIELD_COUNT && (wasRead[field] || _stricmp(name, visionDefFields[field].name)))
            ++field;
        if (field == VISION_FIELD_COUNT)
        {
            CG_PrintWarning(CON_CHANNEL_SYSTEM, "WARNING: unknown dvar '%s' in file '%s'\n", name, filename);
        }
        else
        {
            const char *token = CG_ParseTokenOnLine(&text);
            if (ApplyTokenToField(token, visionDefFields[field], settings))
                wasRead[field] = true;
            else
                CG_PrintWarning(CON_CHANNEL_SYSTEM, "WARNING: malformed dvar '%s' in file '%s'\n", token, filename);
        }
        CG_SkipRestOfLine(&text);
    }
}

// jb_mp_s: 0x1028ED80
static const char *GetVisionSet(const char *name, char *filename)
{
    std::snprintf(filename, 64, "vision/%s.vision", name);
    const RawFile *file = DB_FindXAsset<RawFile>(ASSET_TYPE_RAWFILE, filename);
    if (file && file->buffer)
        return file->buffer;
    CG_PrintError(CON_CHANNEL_SYSTEM, "couldn't open '%s'.\n", filename);
    std::snprintf(filename, 64, "vision/%s.vision", "default");
    file = DB_FindXAsset<RawFile>(ASSET_TYPE_RAWFILE, filename);
    if (file && file->buffer)
        return file->buffer;
    CG_PrintError(CON_CHANNEL_SYSTEM, "couldn't open '%s'. This is a default file that you should have.\n", filename);
    return nullptr;
}

static bool LoadVisionFile(const char *name, visionSetVars_t *resultSettings)
{
    char filename[64];
    const char *text = GetVisionSet(name, filename);
    return text && LoadVisionSettingsFromBuffer(text, filename, resultSettings);
}

// jb_mp_s: 0x1028EE90
static bool GetVisionSetSettings(visionSetVars_t *resultSettings, const char *name)
{
    if (!name[0])
        return false;
    for (int32_t i = 0; i < MAX_PRELOADED_VISIONSETS; ++i)
    {
        if (!_stricmp(name, cg.visionSetPreLoadedName[i]))
        {
            *resultSettings = cg.visionSetPreLoaded[i];
            return true;
        }
    }
    int32_t slot = 0;
    while (slot < MAX_PRELOADED_VISIONSETS && cg.visionSetPreLoadedName[slot][0])
        ++slot;
    if (slot == MAX_PRELOADED_VISIONSETS)
        slot = 0;
    // A file that leaves out a field keeps what the slot had, as in the DLL.
    if (!LoadVisionFile(name, &cg.visionSetPreLoaded[slot]))
        return false;
    *resultSettings = cg.visionSetPreLoaded[slot];
    CG_CopyString(cg.visionSetPreLoadedName[slot], name);
    return true;
}

// jb_mp_s: 0x1028E360
static float LerpVisionValue(visionSetLerpStyle_t style, float from, float to, float fraction)
{
    if (style == VISIONSETLERP_TO_LINEAR)
        return (to - from) * fraction + from;
    if (style == VISIONSETLERP_TO_SMOOTH)
        return (float)((to - from) * std::sin(fraction * 3.141592741012573 * 0.5) + from);
    if (style == VISIONSETLERP_BACKFORTH_SMOOTH)
        fraction = (float)std::sin(fraction * 3.141592741012573 * 0.5);
    if (fraction >= 0.5f)
        return (float)((from - to) * (fraction - 0.5) * 2.0 + to);
    return (float)((to - from) * (double)fraction * 2.0 + from);
}

static bool VisionLerpGoesBack(visionSetLerpStyle_t style)
{
    return style == VISIONSETLERP_BACKFORTH_LINEAR || style == VISIONSETLERP_BACKFORTH_SMOOTH;
}

// jb_mp_s: 0x1028E820
static void LerpVisionVars(float fraction, const visionSetVars_t *from, const visionSetVars_t *to,
    visionSetLerpStyle_t style, visionSetVars_t *result)
{
    for (const visField_t &field : visionDefFields)
    {
        if (field.fieldType == VISION_BOOL)
        {
            const visionSetVars_t *source = !VisionLerpGoesBack(style) || fraction < 0.5f ? to : from;
            *((uint8_t *)result + field.offset) = *((const uint8_t *)source + field.offset);
            continue;
        }
        const float *a = VisionFieldFloats(from, field);
        const float *b = VisionFieldFloats(to, field);
        float *out = VisionFieldFloats(result, field);
        for (int32_t i = 0; i < VisionFieldFloatCount(field); ++i)
            out[i] = LerpVisionValue(style, a[i], b[i], fraction);
    }
}

// jb_mp_s: 0x1028E8E0
static void UpdateVarsLerp(visionSetMode_t mode)
{
    visionSetLerpData_t *lerp = &cg.visionSetLerpData[mode];
    const visionSetVars_t *from = &cg.visionSetFrom[mode];
    const visionSetVars_t *to = &cg.visionSetTo[mode];
    visionSetVars_t *result = &cg.visionSetCurrent[mode];
    if (lerp->style < VISIONSETLERP_TO_LINEAR)
        return;
    if (lerp->timeStart + lerp->timeDuration < cg.time)
    {
        *result = VisionLerpGoesBack(lerp->style) ? *from : *to;
        lerp->style = VISIONSETLERP_NONE;
        cg.visionSetSecondaryFrac = 0.0f;
        return;
    }
    const float fraction = (float)(cg.time - lerp->timeStart) / (float)lerp->timeDuration;
    const float secondary = cgv.cg_secondaryVisionSet.value;
    for (const visField_t &field : visionDefFields)
    {
        const float *a = VisionFieldFloats(from, field);
        const float *b = VisionFieldFloats(to, field);
        const float *c = VisionFieldFloats(&cg.visionSetSecondary, field);
        float *out = VisionFieldFloats(result, field);
        if (field.fieldType == VISION_BOOL)
        {
            const bool goesBack = VisionLerpGoesBack(lerp->style);
            uint8_t value = *(const uint8_t *)(goesBack && fraction >= 0.5f ? a : b);
            if (goesBack && secondary >= 0.5f)
                value = *(const uint8_t *)c;
            *(uint8_t *)out = value;
            continue;
        }
        for (int32_t i = 0; i < VisionFieldFloatCount(field); ++i)
        {
            out[i] = LerpVisionValue(lerp->style, a[i], b[i], fraction);
            if (secondary <= 0.0f)
                continue;
            // A single number goes from the second set to the first, a vector the other way (0x1028EA2F, 0x1028E9D4).
            out[i] = field.fieldType == VISION_FLOAT ? LerpVisionValue(lerp->style, c[i], out[i], secondary)
                                                     : LerpVisionValue(lerp->style, out[i], c[i], secondary);
        }
    }
}

// jb_mp_s: 0x1028F080
static bool CG_VisionSetStartLerp(visionSetMode_t mode, visionSetLerpStyle_t style, const char *name, int32_t duration)
{
    visionSetLerpData_t *lerp = &cg.visionSetLerpData[mode];
    if (duration < 0)
        duration = lerp->timeDuration < 0 ? 0 : lerp->timeDuration;
    lerp->style = style;
    lerp->timeDuration = duration;
    lerp->timeStart = cg.time;
    if (duration <= 0 || style == VISIONSETLERP_UNDEFINED)
    {
        if (!GetVisionSetSettings(&cg.visionSetCurrent[mode], name))
            return false;
        lerp->style = VISIONSETLERP_NONE;
        return true;
    }
    if (!GetVisionSetSettings(&cg.visionSetTo[mode], name))
        return false;
    cg.visionSetFrom[mode] = cg.visionSetCurrent[mode];
    if (style == VISIONSETLERP_NONE)
        cg.visionSetCurrent[mode] = cg.visionSetTo[mode];
    return true;
}

// "<name> <ms>"
static void CG_VisionSetFromConfigString(visionSetMode_t mode, const char *configString)
{
    const char *text = configString;
    char name[MAX_TOKEN_SIZE];
    std::strcpy(name, CG_ParseToken(&text));
    if (!name[0] || !_stricmp(cg.visionName[mode], name))
        return;
    CG_CopyString(cg.visionName[mode], name);
    CG_VisionSetStartLerp(mode, VISIONSETLERP_TO_SMOOTH, cg.visionName[mode], atoi(CG_ParseToken(&text)));
}

// jb_mp_s: 0x1028F9D0
void CG_VisionSetConfigString_Naked()
{
    const clientInfo_t *ci = &cg.bgs.clientinfo[cg.clientNum];
    const bool axis = ci->infoValid && ci->team == TEAM_AXIS;
    CG_VisionSetFromConfigString(VISIONSETMODE_NAKED,
        CG_ConfigString(axis ? CS_VISIONSET_AXIS : CS_VISIONSET_ALLIES));
}

// jb_mp_s: 0x1028F8B0
void CG_VisionSetConfigString_Night()
{
    const char *text = CG_ConfigString(CS_VISIONSET_NIGHT);
    char name[MAX_TOKEN_SIZE];
    std::strcpy(name, CG_ParseToken(&text));
    int32_t weaponLerpTime = -1;
    const WeaponDef *weapDef = cg.predictedPlayerState.weapon ? cgi.getWeaponDef(cg.predictedPlayerState.weapon) : nullptr;
    if (weapDef && weapDef->szNightVisionSet && weapDef->szNightVisionSet[0])
    {
        CG_CopyString(name, weapDef->szNightVisionSet);
        weaponLerpTime = weapDef->nightVisionSetLerpTime;
    }
    char *current = cg.visionName[VISIONSETMODE_NIGHT];
    if (!name[0] || !_stricmp(current, name))
        return;
    CG_CopyString(cg.visionName[VISIONSETMODE_NIGHT], name);
    int32_t duration = atoi(CG_ParseToken(&text));
    if (weaponLerpTime != -1)
        duration = weaponLerpTime;
    CG_VisionSetStartLerp(VISIONSETMODE_NIGHT, VISIONSETLERP_TO_SMOOTH, current, duration);
}

// jb_mp_s: 0x1028F7F0
void CG_VisionSetConfigString_Flagged()
{
    CG_VisionSetFromConfigString(VISIONSETMODE_FLAGGED, CG_ConfigString(CS_VISIONSET_FLAGGED));
}

// jb_mp_s: 0x1028EFC0
void CG_VisionSetConfigString_Secondary()
{
    const char *text = CG_ConfigString(CS_VISIONSET_SECONDARY);
    const char *name = CG_ParseToken(&text);
    if (!name[0] || !_stricmp(cg.visionNameSecondary, name))
        return;
    CG_CopyString(cg.visionNameSecondary, name);
    if (GetVisionSetSettings(&cg.visionSetSecondary, cg.visionNameSecondary))
        cg.visionSetSecondaryLerp = { 0, 0, VISIONSETLERP_TO_LINEAR };
}

// jb_mp_s: 0x1028FAB0
void CG_InitVisionSets()
{
    static const char *const names[VISIONSETMODECOUNT] = { "default", "default_night", "default" };
    static const visionSetLerpStyle_t styles[VISIONSETMODECOUNT] = { VISIONSETLERP_NONE, VISIONSETLERP_TO_SMOOTH,
        VISIONSETLERP_TO_LINEAR };
    for (int32_t mode = 0; mode < VISIONSETMODECOUNT; ++mode)
    {
        CG_CopyString(cg.visionName[mode], names[mode]);
        cg.visionSetLerpData[mode] = { cg.time, 1, styles[mode] };
        if (!GetVisionSetSettings(&cg.visionSetTo[mode], cg.visionName[mode]))
            continue;
        if (mode == VISIONSETMODE_NAKED)
        {
            // The DLL copies all three sets here.
            std::memcpy(cg.visionSetFrom, cg.visionSetCurrent, sizeof(cg.visionSetFrom));
            cg.visionSetCurrent[mode] = cg.visionSetTo[mode];
        }
        else
        {
            cg.visionSetFrom[mode] = cg.visionSetCurrent[mode];
        }
    }
    cg.visionSetPrevMode = VISIONSETMODE_NAKED;
}

// Once a frame, before the view is made. jb_mp_s: 0x1028FBE0
void CG_VisionSetsUpdate()
{
    if (cg.visionName[VISIONSETMODE_NAKED][0])
    {
        CG_VisionSetConfigString_Naked();
        CG_VisionSetConfigString_Night();
        CG_VisionSetConfigString_Flagged();
        CG_VisionSetConfigString_Secondary();
    }
    else
    {
        CG_InitVisionSets();
    }
    for (int32_t mode = 0; mode < VISIONSETMODECOUNT; ++mode)
        UpdateVarsLerp((visionSetMode_t)mode);
    if (!cg.weaponDofActive)
        return;
    for (visionSetVars_t &vars : cg.visionSetCurrent)
    {
        vars.dofEnabled = true;
        vars.dofNearBlur = cg.weaponDofBlur;
        vars.dofNearStart = cg.weaponDofStart;
        vars.dofNearEnd = cg.weaponDofEnd;
    }
}

// jb_mp_s: 0x1028E240, 0x1028E260
bool CG_LookingThroughNightVision()
{
    if (cgi.connectionState() < 10 || cgv.nightVisionDisableEffects.enabled)
        return false;
    const playerState_t *ps = &cg.predictedPlayerState;
    const WeaponDef *weapDef = cgi.getWeaponDef(CG_GetViewmodelWeapon(ps));
    if (ps->weaponstate == WEAPON_NIGHTVISION_WEAR)
        return weapDef->nightVisionWearTime - ps->weaponTime >= weapDef->nightVisionWearTimePowerUp;
    if (ps->weaponstate == WEAPON_NIGHTVISION_REMOVE)
        return weapDef->nightVisionRemoveTime - ps->weaponTime <= weapDef->nightVisionRemoveTimePowerDown;
    if (ps->weapFlags & PWF_NIGHTVISION_ON)
        return true;
    // A scope with its own vision set.
    if (!weapDef->szNightVisionSet || !weapDef->szNightVisionSet[0] || ps->fWeaponPosFrac != 1.0f
        || ps->coverState.flags & COVER_MODE_DASH)
    {
        return false;
    }
    return !(ps->coverState.flags & (COVER_IN_COVER | COVER_MODE_ENTER_COVER)) || cgi.isCoverAimingWithScope(ps);
}

// The screen goes black and back while the goggles go on or off. 1: all to see. jb_mp_s: 0x1028E5E0
static float VisionFadeValue()
{
    const playerState_t *ps = &cg.predictedPlayerState;
    const int32_t weapon = CG_GetViewmodelWeapon(ps);
    if (!weapon)
        return 1.0f;
    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);
    float duration;
    int32_t passed;
    if (ps->weaponstate == WEAPON_NIGHTVISION_WEAR)
    {
        const int32_t time = weapDef->nightVisionWearTime - ps->weaponTime;
        if (time <= weapDef->nightVisionWearTimeFadeOutEnd)
        {
            duration = cgv.nightVisionFadeInOutTime.value;
            passed = weapDef->nightVisionWearTimeFadeOutEnd - time;
        }
        else if (time >= weapDef->nightVisionWearTimePowerUp)
        {
            duration = cgv.nightVisionPowerOnTime.value;
            passed = time - weapDef->nightVisionWearTimePowerUp;
        }
        else
        {
            return 0.0f;
        }
    }
    else if (ps->weaponstate == WEAPON_NIGHTVISION_REMOVE)
    {
        const int32_t time = weapDef->nightVisionRemoveTime - ps->weaponTime;
        if (time < weapDef->nightVisionRemoveTimePowerDown)
            return 1.0f;
        if (time < weapDef->nightVisionRemoveTimeFadeInStart)
            return 0.0f;
        duration = cgv.nightVisionFadeInOutTime.value;
        passed = time - weapDef->nightVisionRemoveTimeFadeInStart;
    }
    else
    {
        return 1.0f;
    }
    const float fraction = (float)((float)passed / (duration * 1000.0));
    return fraction < 0.0f ? 0.0f : fraction < 1.0f ? fraction : 1.0f;
}

static void CopyVisionSetToRefdef(const visionSetVars_t &vars)
{
    refdef_t &rd = cg.refdef;
    rd.filmEnabled = vars.filmEnabled;
    rd.filmColorTemp = vars.filmColorTemp;
    rd.filmHue = vars.filmHue;
    rd.filmSaturation = vars.filmSaturation;
    rd.filmBrightness = vars.filmBrightness;
    rd.filmContrast = vars.filmContrast;
    rd.filmInvert = vars.filmInvert;
    std::memcpy(rd.filmBlackLevel, vars.filmBlackLevel, sizeof(rd.filmBlackLevel));
    std::memcpy(rd.filmWhiteLevel, vars.filmWhiteLevel, sizeof(rd.filmWhiteLevel));
    std::memcpy(rd.filmTintDLRange, vars.filmTintDLRange, sizeof(rd.filmTintDLRange));
    std::memcpy(rd.filmDarkTint, vars.filmDarkTint, sizeof(rd.filmDarkTint));
    std::memcpy(rd.filmMidTint, vars.filmMidTint, sizeof(rd.filmMidTint));
    std::memcpy(rd.filmLightTint, vars.filmLightTint, sizeof(rd.filmLightTint));
    rd.glowEnabled = vars.glowEnabled;
    rd.glowBloomCutoff = vars.glowBloomCutoff;
    rd.glowBloomDesaturation = vars.glowBloomDesaturation;
    rd.glowBloomIntensity0 = vars.glowBloomIntensity0;
    rd.glowRadius0 = vars.glowRadius0;
    rd.glow2Enabled = vars.glow2Enabled;
    rd.glow2BloomCutoff = vars.glow2BloomCutoff;
    rd.glow2BloomDesaturation = vars.glow2BloomDesaturation;
    rd.glow2BloomIntensity = vars.glow2BloomIntensity;
    rd.glow2Radius = vars.glow2Radius;
    rd.rayExpansion = vars.rayExpansion;
    rd.rayIntensity = vars.rayIntensity;
    rd.rayFalloff = vars.rayFalloff;
    std::memcpy(rd.godraysColorTint, vars.godraysColorTint, sizeof(rd.godraysColorTint));
    if (rd.godraysColorTint[0] == 0.0f && rd.godraysColorTint[1] == 0.0f && rd.godraysColorTint[2] == 0.0f)
        rd.godraysColorTint[0] = rd.godraysColorTint[1] = rd.godraysColorTint[2] = 1.0f;
    rd.dof.nearBlur = vars.dofNearBlur;
    rd.dof.farBlur = vars.dofFarBlur;
    rd.dof.nearStart = vars.dofNearStart;
    rd.dof.nearEnd = vars.dofNearEnd;
    rd.dof.farStart = vars.dofFarStart;
    rd.dof.farEnd = vars.dofFarEnd;
    if (rd.dof.nearBlur < 4.0f)
        rd.dof.nearBlur = 4.0f;
    rd.reviveEnabled = vars.reviveEnabled;
    rd.reviveContrastEdge = vars.reviveContrastEdge;
    rd.reviveBrightnessEdge = vars.reviveBrightnessEdge;
    rd.reviveDesaturationEdge = vars.reviveDesaturationEdge;
    std::memcpy(rd.reviveDarkTintEdge, vars.reviveDarkTintEdge, sizeof(rd.reviveDarkTintEdge));
    std::memcpy(rd.reviveLightTintEdge, vars.reviveLightTintEdge, sizeof(rd.reviveLightTintEdge));
    rd.reviveBlurRadiusEdge = vars.reviveBlurRadiusEdge;
    rd.reviveHighThreshold = vars.reviveHighThreshold;
    rd.reviveLowThreshold = vars.reviveLowThreshold;
    rd.reviveHighlightRange[0] = vars.reviveContrastCenter;
    rd.reviveHighlightRange[1] = vars.reviveBrightnessCenter;
    rd.reviveDesaturationCenter = vars.reviveDesaturationCenter;
    std::memcpy(rd.reviveDarkTintCenter, vars.reviveDarkTintCenter, sizeof(rd.reviveDarkTintCenter));
    std::memcpy(rd.reviveLightTintCenter, vars.reviveLightTintCenter, sizeof(rd.reviveLightTintCenter));
}

// Every number of the vision set by itself between two sets. The flags are those of 'to'. jb_mp_s: 0x1028D430
static void FadeVisionVars(const visionSetVars_t *to, const visionSetVars_t *from, float fraction,
    visionSetVars_t *result)
{
    for (const visField_t &field : visionDefFields)
    {
        if (field.fieldType == VISION_BOOL)
        {
            *((uint8_t *)result + field.offset) = *((const uint8_t *)to + field.offset);
            continue;
        }
        const float *a = VisionFieldFloats(to, field);
        const float *b = VisionFieldFloats(from, field);
        float *out = VisionFieldFloats(result, field);
        for (int32_t i = 0; i < VisionFieldFloatCount(field); ++i)
            out[i] = (float)((double)a[i] * fraction + b[i] * (1.0 - fraction));
    }
}

// jb_mp_s: 0x1028F150
void CG_VisionSetApplyToRefdef()
{
    visionSetMode_t mode = VISIONSETMODE_NAKED;
    if (CG_LookingThroughNightVision())
        mode = VISIONSETMODE_NIGHT;
    else if (cg.predictedPlayerState.eFlags & 0x2000000)
        mode = VISIONSETMODE_FLAGGED;

    if (cg.visionSetMode != mode)
    {
        static const visionSetLerpStyle_t styles[VISIONSETMODECOUNT] = { VISIONSETLERP_TO_SMOOTH,
            VISIONSETLERP_TO_SMOOTH, VISIONSETLERP_TO_LINEAR };
        cg.visionSetPrevMode = cg.visionSetMode;
        CG_VisionSetStartLerp(mode, styles[mode], cg.visionName[mode],
            cg.visionSetMode == VISIONSETMODE_NIGHT ? 0 : -1);
        cg.visionSetFrom[mode] = cg.visionSetCurrent[cg.visionSetPrevMode];
        UpdateVarsLerp(mode);
    }
    const float secondary = cgv.cg_secondaryVisionSet.value;
    if (cg.visionSetSecondaryFrac != secondary && cg.visionSetLerpData[mode].style == VISIONSETLERP_NONE
        && cg.visionSetSecondaryLerp.style != VISIONSETLERP_UNDEFINED)
    {
        LerpVisionVars(secondary, &cg.visionSetTo[mode], &cg.visionSetSecondary, cg.visionSetSecondaryLerp.style,
            &cg.visionSetCurrent[mode]);
        cg.visionSetSecondaryFrac = secondary;
    }
    cg.visionSetMode = mode;
    if (cg.visionSetLerpData[mode].style == VISIONSETLERP_UNDEFINED)
    {
        cg.refdef.filmEnabled = false;
        cg.refdef.glowEnabled = false;
        return;
    }
    const float fade = VisionFadeValue();
    if (mode != VISIONSETMODE_NIGHT && fade != 1.0f)
    {
        visionSetVars_t faded;
        FadeVisionVars(&cg.visionSetCurrent[mode], &cg.visionSetCurrent[cg.visionSetPrevMode], fade, &faded);
        CopyVisionSetToRefdef(faded);
        return;
    }
    CopyVisionSetToRefdef(cg.visionSetCurrent[mode]);
    if (fade == 1.0f)
        return;
    refdef_t &rd = cg.refdef;
    const float dark = 1.0f - fade;
    rd.glowBloomCutoff = rd.glowBloomCutoff * fade + dark;
    rd.glowBloomDesaturation *= fade;
    rd.filmBrightness = rd.filmBrightness * fade - dark;
    rd.filmContrast = rd.filmContrast * fade + dark;
    rd.unknown_118 *= fade;
    for (int32_t i = 0; i < 3; ++i)
    {
        rd.filmDarkTint[i] *= fade;
        rd.filmLightTint[i] *= fade;
    }
}

} // namespace qos
