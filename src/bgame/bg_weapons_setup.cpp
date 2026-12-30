// The table of loaded weapons, and the files that go with it.

#include "bg_local.h"
#include "bg_weapons.h"
#include "database/zone/load_menu.h"
#include "database/zone/zone_registry.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

constexpr int32_t MAX_PLAYER_ANIM_TYPES = 64;

static WeaponDef *bg_weaponDefs[MAX_WEAPONS]; // jb_mp_s: 0x118DA878
static int32_t bg_lastParsedWeaponIndex;
// The first weapon of each ammunition, clip and shared cap. jb_mp_s: 0x118DAC78, 0x118DB080, 0x118DA478
static WeaponDef *bg_weapAmmoTypes[MAX_WEAPONS];
static WeaponDef *bg_weapClips[MAX_WEAPONS];
static WeaponDef *bg_sharedAmmoCaps[MAX_WEAPONS];
static int32_t bg_numAmmoTypes;
static int32_t bg_numWeapClips;
static int32_t bg_numSharedAmmoCaps;

static char g_playerAnimTypeNames[MAX_PLAYER_ANIM_TYPES][32]; // jb_mp_s: 0x118EC488
static int32_t g_playerAnimTypeNamesCount;
static float g_penetrationDepthTable[PENETRATE_TYPE_COUNT][SURF_TYPE_COUNT]; // jb_mp_s: 0x118DB480
static bool g_penetrationDepthLoaded;

// jb_mp_s: 0x105566FC, 0x10556614, 0x1055670C, 0x10557040
static const char *const szWeapTypeNames[WEAPTYPE_NUM] = { "bullet", "grenade", "projectile", "binoculars" };
static const char *const szWeapInventoryTypeNames[WEAPINVENTORYCOUNT] = { "primary", "offhand", "item", "altmode",
    "sidearm", "power" };
static const char *const szWeapAnimNames[NUM_WEAP_ANIMS] = {
    "root", "idle", "empty_idle", "fire", "hold_fire", "lastshot", "rechamber", "melee", "melee2", "reload",
    "reload_empty", "reload_start", "reload_end", "raise", "first_raise", "drop", "alt_raise", "alt_drop",
    "quick_raise", "quick_drop", "empty_raise", "empty_drop", "sprint_in", "sprint_loop", "sprint_out", "detonate",
    "nightvision_wear", "nightvision_remove", "ads_fire", "ads_lastshot", "ads_rechamber", "silencer_on",
    "silencer_off", "ads_up", "ads_down",
};

static const char *TextOf(const char *text)
{
    return text ? text : "";
}

// ---- lookup ----

// jb_mp_s: 0x102199A0
const WeaponDef *BG_GetWeaponDef(uint32_t weaponIndex)
{
    if (weaponIndex > (uint32_t)bg_lastParsedWeaponIndex || !bg_weaponDefs[weaponIndex])
        BG_Error("BG_GetWeaponDef: bad weapon index %i of %i\n", weaponIndex, bg_lastParsedWeaponIndex + 1);
    return bg_weaponDefs[weaponIndex];
}

int32_t BG_GetNumWeapons()
{
    return bg_lastParsedWeaponIndex + 1;
}

// jb_mp_s: 0x10219950
int32_t BG_GetNumAmmoClips()
{
    return bg_numWeapClips;
}

// jb_mp_s: 0x10219970
int32_t BG_GetWeaponIndex(const WeaponDef *weapDef)
{
    for (int32_t i = 0; i <= bg_lastParsedWeaponIndex; ++i)
    {
        if (bg_weaponDefs[i] == weapDef)
            return i;
    }
    return 0;
}

// jb_mp_s: 0x1021BD30
int32_t BG_FindWeaponIndexForName(const char *name)
{
    if (!name)
        return 0;
    for (int32_t i = 1; i <= bg_lastParsedWeaponIndex; ++i)
    {
        if (!_stricmp(name, TextOf(bg_weaponDefs[i]->szInternalName)))
            return i;
    }
    return 0;
}

// ---- registering ----

// jb_mp_s: 0x10219AE0
static void BG_SetupAmmoIndexes(int32_t weapIndex)
{
    WeaponDef *const weapDef = bg_weaponDefs[weapIndex];
    int32_t i = 0;
    while (i < bg_numAmmoTypes && std::strcmp(TextOf(bg_weapAmmoTypes[i]->szAmmoName), TextOf(weapDef->szAmmoName)))
        ++i;
    if (i == bg_numAmmoTypes)
        bg_weapAmmoTypes[bg_numAmmoTypes++] = weapDef;
    weapDef->iAmmoIndex = i;
}

// jb_mp_s: 0x10219A60
static void BG_SetupClipIndexes(int32_t weapIndex)
{
    WeaponDef *const weapDef = bg_weaponDefs[weapIndex];
    int32_t i = 0;
    while (i < bg_numWeapClips && std::strcmp(TextOf(bg_weapClips[i]->szClipName), TextOf(weapDef->szClipName)))
        ++i;
    if (i == bg_numWeapClips)
        bg_weapClips[bg_numWeapClips++] = weapDef;
    weapDef->iClipIndex = i;
}

// jb_mp_s: 0x1021CE50
static void BG_SetupSharedAmmoIndexes(int32_t weapIndex)
{
    WeaponDef *const weapDef = bg_weaponDefs[weapIndex];
    const char *const capName = TextOf(weapDef->szSharedAmmoCapName);
    weapDef->iSharedAmmoCapIndex = -1;
    if (!*capName)
        return;
    BG_DPrintf("%s: %s\n", TextOf(weapDef->szInternalName), capName);

    int32_t cap = 0;
    while (cap < bg_numSharedAmmoCaps && _stricmp(TextOf(bg_sharedAmmoCaps[cap]->szSharedAmmoCapName), capName))
        ++cap;
    weapDef->iSharedAmmoCapIndex = cap;
    if (cap == bg_numSharedAmmoCaps)
    {
        bg_sharedAmmoCaps[bg_numSharedAmmoCaps++] = weapDef;
        return;
    }
    const WeaponDef *const first = bg_sharedAmmoCaps[cap];
    if (first->iSharedAmmoCap == weapDef->iSharedAmmoCap || !cap)
        return;
    for (int32_t i = 1; i < weapIndex; ++i)
    {
        const WeaponDef *const other = bg_weaponDefs[i];
        if (!_stricmp(TextOf(first->szSharedAmmoCapName), TextOf(other->szSharedAmmoCapName)) &&
            other->iSharedAmmoCap == first->iSharedAmmoCap)
            BG_Error("Shared ammo cap mismatch for \"%s\" shared ammo cap: '%s\" set it to %i, but \"%s\" already "
                     "set it to %i.\n", capName, TextOf(weapDef->szInternalName), weapDef->iSharedAmmoCap,
                TextOf(other->szInternalName), other->iSharedAmmoCap);
    }
}

// jb_mp_s: 0x102199B0
static void BG_SetupWeaponAlts(int32_t weapIndex, void (*registerWeapon)(int32_t weaponIndex))
{
    WeaponDef *const weapDef = bg_weaponDefs[weapIndex];
    weapDef->altWeaponIndex = 0;
    weapDef->silencerWeaponIndex = 0;
    if (*TextOf(weapDef->szAltWeaponName))
    {
        weapDef->altWeaponIndex = BG_GetWeaponIndexForName(weapDef->szAltWeaponName, registerWeapon);
        if (!weapDef->altWeaponIndex)
            BG_Error("could not find altWeapon '%s' for weapon '%s'", weapDef->szAltWeaponName,
                TextOf(weapDef->szInternalName));
    }
    if (*TextOf(weapDef->szSilencerWeaponName))
    {
        weapDef->silencerWeaponIndex = BG_GetWeaponIndexForName(weapDef->szSilencerWeaponName, registerWeapon);
        if (!weapDef->silencerWeaponIndex)
            BG_Error("could not find (Un)Silenced Weapon '%s' for weapon '%s'", weapDef->szSilencerWeaponName,
                TextOf(weapDef->szInternalName));
    }
}

static void BG_SetupWeaponIndexes(int32_t weapIndex)
{
    BG_SetupAmmoIndexes(weapIndex);
    BG_SetupSharedAmmoIndexes(weapIndex);
    BG_SetupClipIndexes(weapIndex);
}

// jb_mp_s: 0x1021CFD0
void BG_FillInAllWeaponItems()
{
    for (int32_t i = 1; i <= bg_lastParsedWeaponIndex; ++i)
        BG_SetupWeaponIndexes(i);
}

// jb_mp_s: 0x1021D060, 0x1021D010
int32_t BG_GetWeaponIndexForName(const char *name, void (*registerWeapon)(int32_t weaponIndex))
{
    if (!*name || !_stricmp(name, "none"))
        return 0;
    const int32_t found = BG_FindWeaponIndexForName(name);
    if (found)
        return found;
    WeaponDef *const weapDef = DB_FindXAsset<WeaponDef>(ASSET_TYPE_WEAPON, name);
    if (!weapDef)
    {
        BG_DPrintf("Couldn't find weapon \"%s\"\n", name);
        return 0;
    }
    // SUQOS: DEVIATION - the DLL has no check here and would write past the table
    if (bg_lastParsedWeaponIndex + 1 >= MAX_WEAPONS)
        BG_Error("Too many weapons: \"%s\"\n", name);
    const int32_t weapIndex = ++bg_lastParsedWeaponIndex;
    bg_weaponDefs[weapIndex] = weapDef;
    BG_SetupWeaponIndexes(weapIndex);
    BG_SetupWeaponAlts(weapIndex, registerWeapon);
    if (registerWeapon)
        registerWeapon(weapIndex);
    return weapIndex;
}

// ---- the files ----

static const char *BG_GetRawFileText(const char *name)
{
    const RawFile *const file = DB_FindXAsset<RawFile>(ASSET_TYPE_RAWFILE, name);
    return file ? file->buffer : nullptr;
}

// jb_mp_s: 0x1020DF20
static void BG_LoadPlayerAnimTypes()
{
    static constexpr char FILE_NAME[] = "mp/playeranimtypes.txt";

    g_playerAnimTypeNamesCount = 0;
    const char *text = BG_GetRawFileText(FILE_NAME);
    if (!text)
        BG_Error("Couldn't load file '%s'", FILE_NAME);
    for (;;)
    {
        while (*text && (uint8_t)*text <= ' ')
            ++text;
        if (!*text)
            break;
        const char *const start = text;
        while ((uint8_t)*text > ' ')
            ++text;
        if (g_playerAnimTypeNamesCount >= MAX_PLAYER_ANIM_TYPES)
            BG_Error("Player anim type array size exceeded");
        snprintf(g_playerAnimTypeNames[g_playerAnimTypeNamesCount++], sizeof(g_playerAnimTypeNames[0]), "%.*s",
            (int)(text - start), start);
    }
}

// jb_mp_s: 0x10220A70
void BG_LoadDefaultWeaponDef()
{
    BG_ShutdownWeapons();
    WeaponDef *const weapDef = DB_FindXAsset<WeaponDef>(ASSET_TYPE_WEAPON, "defaultweapon_mp");
    if (!weapDef)
        BG_Error("Couldn't find weapon \"%s\"\n", "defaultweapon_mp");
    bg_weaponDefs[0] = weapDef;
    bg_weapAmmoTypes[0] = weapDef;
    bg_weapClips[0] = weapDef;
    bg_sharedAmmoCaps[0] = weapDef;
    bg_numAmmoTypes = 1;
    bg_numWeapClips = 1;
    bg_numSharedAmmoCaps = 1;
    BG_LoadPlayerAnimTypes();
}

// jb_mp_s: 0x10219B70
void BG_ShutdownWeapons()
{
    bg_lastParsedWeaponIndex = 0;
    std::memset(bg_weaponDefs, 0, sizeof(bg_weaponDefs));
    bg_numAmmoTypes = 0;
    bg_numWeapClips = 0;
    bg_numSharedAmmoCaps = 0;
    g_penetrationDepthLoaded = false;
}

static WeaponTableOwner s_weaponTableOwner; // 0x11A761EC

// in 0x10181EF0 and 0x102C2180
bool BG_TakeWeaponTable(WeaponTableOwner owner)
{
    if (bg_lastParsedWeaponIndex)
        return false;
    s_weaponTableOwner = owner;
    BG_LoadDefaultWeaponDef();
    BG_LoadPenetrationDepthTable();
    return true;
}

// in 0x102F5690 and 0x102C1800
void BG_ReleaseWeaponTable(WeaponTableOwner owner)
{
    if (s_weaponTableOwner != owner)
        return;
    s_weaponTableOwner = WEAPON_TABLE_NO_OWNER;
    BG_ShutdownWeapons();
}

// jb_mp_s: 0x10220C40, 0x10220AF0
void BG_LoadPenetrationDepthTable()
{
    static constexpr char FILE_NAME[] = "info/bullet_penetration_mp";
    static constexpr char HEADER[] = "BULLET_PEN_TABLE";
    static const char *const rowNames[PENETRATE_TYPE_COUNT] = { nullptr, "small", "medium", "large" };

    if (g_penetrationDepthLoaded)
        return;
    std::memset(g_penetrationDepthTable, 0, sizeof(g_penetrationDepthTable));
    const char *info = BG_GetRawFileText(FILE_NAME);
    if (!info || std::strncmp(info, HEADER, sizeof(HEADER) - 1))
        BG_Error("Error parsing bullet penetration table [%s].\n", FILE_NAME);
    info += sizeof(HEADER) - 1;

    char key[INFO_PART_SIZE];
    char value[INFO_PART_SIZE];
    while (BG_NextInfoPair(&info, key, value))
    {
        for (int32_t type = PENETRATE_TYPE_SMALL; type < PENETRATE_TYPE_COUNT; ++type)
        {
            for (int32_t surface = 0; surface < SURF_TYPE_COUNT; ++surface)
            {
                char name[256];
                snprintf(name, sizeof(name), "%s_%s", rowNames[type],
                    surface ? infoParms[surface - 1].name : "default");
                if (!_stricmp(key, name))
                    g_penetrationDepthTable[type][surface] = (float)std::atof(value);
            }
        }
    }
    g_penetrationDepthLoaded = true;
}

float BG_GetSurfacePenetrationDepth(const WeaponDef *weapDef, int32_t surfaceType)
{
    if ((uint32_t)weapDef->penetrateType >= (uint32_t)PENETRATE_TYPE_COUNT ||
        (uint32_t)surfaceType >= (uint32_t)SURF_TYPE_COUNT)
        return 0.0f;
    return g_penetrationDepthTable[weapDef->penetrateType][surfaceType];
}

// ---- names ----

const char *BG_GetWeaponTypeName(weapType_t type)
{
    return szWeapTypeNames[type];
}

const char *BG_GetWeaponClassName(weapClass_t type)
{
    // jb_mp_s: 0x10556614
    static const char *const szWeapClassNames[WEAPCLASS_NUM] = { "unarmed", "rifle", "mg", "smg", "spread", "pistol",
        "grenade", "rocketlauncher", "turret", "non-player", "item", "taser", "phone" };
    return szWeapClassNames[type];
}

const char *BG_GetWeaponInventoryTypeName(weapInventoryType_t type)
{
    return szWeapInventoryTypeNames[type];
}

const char *BG_GetPlayerAnimTypeName(int32_t playerAnimType)
{
    if ((uint32_t)playerAnimType >= (uint32_t)g_playerAnimTypeNamesCount)
        return "";
    return g_playerAnimTypeNames[playerAnimType];
}

int32_t BG_GetNumPlayerAnimTypes()
{
    return g_playerAnimTypeNamesCount;
}

// jb_mp_s: 0x10220A20
int32_t BG_GetWeapAnimFromName(const char *name)
{
    for (int32_t i = 0; i < NUM_WEAP_ANIMS; ++i)
    {
        if (!_stricmp(name, szWeapAnimNames[i]))
            return i;
    }
    BG_Error("BG_GetWeapAnimFromName: unknown weapAnimFiles_t for '%s'", name);
}

// jb_mp_s: 0x1021BC00
int32_t BG_GetPhoneModeForName(const char *name)
{
    static const char *const phoneModeNames[] = { "minimap", "camera", "boommic", "flashdrive", "objectives",
        "videocall", "mechlockpick", "eleclockpick", "taser", "fullmap" };
    for (int32_t i = 0; i < (int32_t)(sizeof(phoneModeNames) / sizeof(phoneModeNames[0])); ++i)
    {
        if (!_stricmp(name, phoneModeNames[i]))
            return i;
    }
    return PHONE_MODE_CAMERA;
}

} // namespace qos
