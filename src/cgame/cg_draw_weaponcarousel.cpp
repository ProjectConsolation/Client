// The weapon carousel (+weaponmenu): three boxes with weapons for the menu "weaponCar". The stock multiplayer files
// have no such menu and bind no key to it, so only the dvars and the change of the weapon are seen.

#include "cg_dvars.h"
#include "cg_import.h"
#include "cg_local.h"

#include <cstring>
#include <string>

namespace qos
{

constexpr int32_t NO_WEAPON = -1;
constexpr int32_t CAROUSEL_HOLD_MSEC = 375;
constexpr int32_t CAROUSEL_SLOTS = 3;
constexpr int32_t CAROUSEL_ALWAYS_ON_TOP = 4; // the weapon with this number, whatever it is

struct WeaponCarouselGroup
{
    int32_t weapons[CAROUSEL_SLOTS] = { NO_WEAPON, NO_WEAPON, NO_WEAPON };

    void Add(int32_t weapon)
    {
        if (weapons[0] == NO_WEAPON)
            weapons[0] = weapon;
        else if (weapons[1] == NO_WEAPON)
            weapons[1] = weapon;
        else
            weapons[2] = weapon; // the last one stays
    }
};

// The DLL has numbers here, which were grenades in some earlier game.
static bool IsCarouselGrenade(int32_t weapon)
{
    return weapon == 4 || weapon == 6 || weapon == 3 || weapon == 53 || weapon == 5 || weapon == 2;
}

// The names are the same up to the first '_'. jb_mp_s: 0x102AFBA0
static bool CG_SameWeaponClass(int32_t weapon, int32_t other)
{
    if (weapon == NO_WEAPON || other == NO_WEAPON)
        return true;
    const char *const name = cgi.getWeaponDef(weapon)->szInternalName;
    const char *const otherName = cgi.getWeaponDef(other)->szInternalName;
    const size_t length = std::strlen(name);
    const size_t otherLength = std::strlen(otherName);
    size_t i = 0;
    for (; i < otherLength && i < length; ++i)
    {
        if (otherName[i] != name[i])
            return false;
        if (otherName[i] == '_')
            return true;
    }
    if (i != otherLength)
        return otherName[i] == '_';
    return i == length || name[i] == '_';
}

static bool CG_SameWeaponClass(int32_t weapon, const WeaponCarouselGroup &group)
{
    return CG_SameWeaponClass(weapon, group.weapons[0]) && CG_SameWeaponClass(weapon, group.weapons[1])
        && CG_SameWeaponClass(weapon, group.weapons[2]);
}

// "x07". Of a gun the DLL shows the number of kinds of clips that the loaded weapons have. jb_mp_s: 0x102AFC60
static std::string CG_GetClipNumber(const playerState_t *ps, int32_t weapon)
{
    if (weapon == NO_WEAPON)
        return "x00";
    int32_t number = cgi.getNumAmmoClips();
    if (IsCarouselGrenade(weapon))
    {
        const WeaponDef *const weapDef = cgi.getWeaponDef(weapon);
        number = ps->ammo[weapDef->iAmmoIndex] + ps->ammoclip[weapDef->iClipIndex];
    }
    const std::string digits = std::to_string(number);
    return number / 10 ? std::string("x") + digits.substr(0, 2) : std::string("x0") + digits.substr(0, 1);
}

static void SetCarouselDvar(const char *name, const std::string &value)
{
    cgi.setDvar(name, value.c_str());
}

// The names of the pictures. jb_mp_s: 0x102AFDB0
static void CG_CorrectWeaponNames()
{
    static const char *const known[] = { "WEAPON_MP5", "WEAPON_WINCHESTER1200", "WEAPON_SKORPION", "WEAPON_RPG7",
        "WEAPON_M249SAW", "WEAPON_M16A4", "WEAPON_M14_SCOPED", "WEAPON_M4CARBINE", "WEAPON_DRAGUNOVSVD", "WEAPON_AT4",
        "WEAPON_AKS74U", "WEAPON_AK47" };
    const auto correct = [](const char *dvar, const CgDvar &value) {
        const std::string name = value.string;
        for (const char *const other : known)
        {
            if (name == other)
                return;
        }
        if (name == "WEAPON_M2FRAGGRENADE")
            SetCarouselDvar(dvar, "WEAPON_FRAGGRENADE");
        else if (name == "WEAPON_USP" || name == "WEAPON_BERETTA" || name == "WEAPON_P99")
            SetCarouselDvar(dvar, "WEAPON_M9BERETTA");
        else
            SetCarouselDvar(dvar, "WEAPON_SLOT1");
    };
    correct("weapimage_bottom", cgv.weapimage_bottom);
    correct("weapimage_middle", cgv.weapimage_middle);
    correct("weapimage_top", cgv.weapimage_top);
    if (cgv.weapimage_op1.string[0])
        SetCarouselDvar("weapimage_op1", "weapon_option1");
    if (cgv.weapimage_op2.string[0])
        SetCarouselDvar("weapimage_op2", "weapon_option2");
}

// The weapon of the lowest box is the selected one.
static void SetCarouselSelection(const char *weaponName)
{
    const int32_t weapon = cgi.getWeaponIndexForName(weaponName);
    SetCarouselDvar("weapon_selection", std::to_string(weapon));
    if (const char *const displayName = cg_weaponsArray[weapon].translatedDisplayName)
        SetCarouselDvar("weapon_displayname", displayName);
}

// Fills the boxes with the weapons that the player has. jb_mp_s: 0x102B0450
void CG_GroupInventoryItems()
{
    if (!cgv.cg_weapon_carousel.enabled)
        return;
    const playerState_t *const ps = &cg.predictedPlayerState;
    WeaponCarouselGroup first, second, grenades;
    for (int32_t i = 0; i < cgi.getNumWeapons(); ++i)
    {
        if (!(ps->weapons[i >> 5] & 1u << (i & 31)))
            continue;
        if (IsCarouselGrenade(i))
            grenades.Add(i);
        else if (CG_SameWeaponClass(i, first))
            first.Add(i);
        else if (CG_SameWeaponClass(i, second))
            second.Add(i);
    }
    // The DLL never turns this on again, so only the orders 3 and 4 come from here.
    SetCarouselDvar("weapcurrent_grenade", "0");
    const auto isIn = [](const WeaponCarouselGroup &group) {
        const int32_t selected = (int32_t)cg.weaponSelect;
        return selected == group.weapons[0] || selected == group.weapons[1] || selected == group.weapons[2];
    };
    if (!cgv.weapmenu_open.enabled)
        SetCarouselDvar("weapimage_order", !isIn(first) && isIn(second) ? "4" : "3");

    struct Box
    {
        const WeaponCarouselGroup *group;
        const char *emptyImage;
    };
    const Box firstBox = { &first, "WEAPON_SLOT1" };
    const Box secondBox = { &second, "WEAPON_SLOT1" };
    const Box grenadeBox = { &grenades, "" };
    const int32_t order = cgv.weapimage_order.integer;
    Box bottom = firstBox, middle = secondBox, top = grenadeBox; // 0 and 3
    if (order == 1)
        bottom = secondBox, middle = grenadeBox, top = firstBox;
    else if (order == 2)
        bottom = grenadeBox, middle = firstBox, top = secondBox;
    else if (order == 4)
        bottom = secondBox, middle = firstBox;

    const auto image = [](const Box &box) {
        const int32_t weapon = box.group->weapons[0];
        return std::string(weapon == NO_WEAPON ? box.emptyImage : cgi.getWeaponDef(weapon)->szDisplayName);
    };
    const auto name = [](const Box &box) {
        const int32_t weapon = box.group->weapons[0];
        return std::string(weapon == NO_WEAPON ? "" : cgi.getWeaponDef(weapon)->szInternalName);
    };
    std::string topImage = image(top), topName = name(top);
    if (order >= 3)
    {
        const WeaponDef *const weapDef = cgi.getWeaponDef(CAROUSEL_ALWAYS_ON_TOP);
        topImage = weapDef->szDisplayName;
        topName = weapDef->szInternalName;
    }
    SetCarouselSelection(name(bottom).c_str());
    SetCarouselDvar("weapimage_bottom", image(bottom));
    SetCarouselDvar("weapimage_middle", image(middle));
    SetCarouselDvar("weapimage_top", topImage);
    SetCarouselDvar("weapname_bottom", name(bottom));
    SetCarouselDvar("weapname_middle", name(middle));
    SetCarouselDvar("weapname_top", topName);

    // The other weapons of the lowest box. Without the first there is no second.
    const auto option = [&bottom](int32_t slot, const char *imageDvar, const char *nameDvar) {
        const int32_t weapon = bottom.group->weapons[1] == NO_WEAPON ? NO_WEAPON : bottom.group->weapons[slot];
        const WeaponDef *const weapDef = weapon == NO_WEAPON ? nullptr : cgi.getWeaponDef(weapon);
        SetCarouselDvar(nameDvar, weapDef ? weapDef->szInternalName : "");
        SetCarouselDvar(imageDvar, weapDef ? weapDef->szDisplayName : "");
    };
    option(1, "weapimage_op1", "weapname_op1");
    option(2, "weapimage_op2", "weapname_op2");
    CG_CorrectWeaponNames();
    SetCarouselDvar("weaponammo_bottom", CG_GetClipNumber(ps, bottom.group->weapons[0]));
    SetCarouselDvar("weaponammo_middle", CG_GetClipNumber(ps, middle.group->weapons[0]));
    SetCarouselDvar("weaponammo_top", CG_GetClipNumber(ps, top.group->weapons[0]));
}

// Takes the weapon of the lowest box. jb_mp_s: 0x102AFD50
void CG_WeaponMenu_Select()
{
    if (!cgv.cg_weapon_carousel.enabled || !cgv.weapname_bottom.string[0])
        return;
    const uint32_t wanted = (uint32_t)cgi.getWeaponIndexForName(cgv.weapname_bottom.string);
    if (!wanted)
        return;
    while (cg.weaponSelect != wanted)
    {
        const uint32_t before = cg.weaponSelect;
        CG_NextWeapon_f();
        if (cg.weaponSelect == before)
            break;
    }
}

static void TurnCarousel(const char *const (&nextOrders)[5])
{
    if (!cgv.cg_weapon_carousel.enabled)
        return;
    SetCarouselDvar("weapimage_order", nextOrders[cgv.weapimage_order.integer]);
    CG_GroupInventoryItems();
}

// jb_mp_s: 0x102B0CA0
void CG_WeaponMenuCycle_Down()
{
    static const char *const nextOrders[] = { "1", "2", "0", "4", "3" };
    TurnCarousel(nextOrders);
}

// jb_mp_s: 0x102B0D50
void CG_WeaponMenuCycle_Up()
{
    static const char *const nextOrders[] = { "2", "0", "1", "4", "3" };
    TurnCarousel(nextOrders);
}

// The next weapon of the lowest box. jb_mp_s: 0x102B0290
void CG_WeaponMenuCycle_Option()
{
    if (!cgv.weapimage_op1.string[0])
        return;
    const bool hasTwo = cgv.weapimage_op2.string[0] != 0;
    const auto turn = [hasTwo](const char *bottomDvar, const std::string bottom, const char *op1Dvar,
                          const std::string op1, const char *op2Dvar, const std::string op2) {
        SetCarouselDvar("weapimage_temp", bottom);
        SetCarouselDvar(bottomDvar, op1);
        SetCarouselDvar(op1Dvar, hasTwo ? op2 : bottom);
        if (hasTwo)
            SetCarouselDvar(op2Dvar, bottom);
    };
    turn("weapimage_bottom", cgv.weapimage_bottom.string, "weapimage_op1", cgv.weapimage_op1.string, "weapimage_op2",
        cgv.weapimage_op2.string);
    turn("weapname_bottom", cgv.weapname_bottom.string, "weapname_op1", cgv.weapname_op1.string, "weapname_op2",
        cgv.weapname_op2.string);
    SetCarouselSelection(cgv.weapname_bottom.string);
}

// Opens the menu, or closes it. jb_mp_s: 0x102B0E00
void CG_WeaponMenu_f()
{
    if (!cgv.cg_weapon_carousel.enabled)
        return;
    if (cgv.weapmenu_open.enabled)
    {
        SetCarouselDvar("weapmenu_open", "0");
        cgi.showWeaponCarousel(false);
    }
    else if (!cgi.keyCatchers())
    {
        SetCarouselDvar("weapmenu_open", "1");
        cgi.showWeaponCarousel(true);
    }
}

// Each frame while +weaponmenu is held. jb_mp_s: 0x102B0EB0
void CG_CheckWeaponCarouselHold(int32_t *openedTime)
{
    if (!cgv.cg_weapon_carousel.enabled || !*openedTime)
        return;
    if (cgi.milliseconds() - *openedTime > CAROUSEL_HOLD_MSEC || cgv.weapmenu_open.enabled)
    {
        *openedTime = 0;
        CG_WeaponMenu_f();
    }
}

} // namespace qos
