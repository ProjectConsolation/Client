// The parts of the hud menus that the client game draws: ammo, weapon, gadgets, stance, sprint, hints.

#include "bgame/bg_playertypes.h"
#include "bgame/bg_public.h"
#include "cg_dvars.h"
#include "cg_import.h"
#include "cg_local.h"
#include "cg_math.h"
#include "cg_text.h"
#include "database/zone/load_menu.h"
#include "database/zone/load_render.h"
#include "qcommon/com_configstrings.h"
#include "universal/snap_float.h"

#include <database/zone/zone_registry.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace qos
{

using namespace bg_math;

constexpr uint32_t PWF_HIDES_WEAPON_HUD = 0x80; // my name
constexpr int32_t MAX_SHOWN_AMMO = 999;
constexpr int32_t KEY_TEXT_SIZE = 256;

static const float s_lowAmmoColor[3] = { 0.89f, 0.18f, 0.0099999998f };

struct OwnerDrawText
{
    const rectDef_s &rect;
    Font_s *font;
    float scale;
    int32_t style;

    void Draw(const char *text, float x, float y, const float *color) const
    {
        cgi.drawText(text, 0x7FFFFFFF, font, x, y, rect.horzAlign, rect.vertAlign, scale, color, style);
    }
    // In the units of the 640x480 screen
    int32_t Width(const char *text) const
    {
        return (int32_t)((double)cgi.textWidth(text, 0, font) * (float)(scale * 48.0 / font->pixelHeight));
    }
    // Whole units; rounding makes some fonts one unit lower than scale * 48.
    float LineHeight() const
    {
        return (float)(int32_t)((double)(float)(scale * 48.0 / font->pixelHeight) * (float)font->pixelHeight);
    }
    void DrawCentered(const char *text, float wider, float y, const float *color) const
    {
        Draw(text, ((float)Width(text) + wider) * -0.5f, y, color);
    }
};

static void DrawPicInRect(const rectDef_s &rect, float x, float y, float w, float h, const float *color, Material *material)
{
    // Without a material the renderer takes the default one, as in the DLL.
    cgi.drawPic(x, y, w, h, rect.horzAlign, rect.vertAlign, color, material);
}

// ---- fading ----

// How much of a part of the hud is to be seen. The dvar is the time in seconds, 0: always. jb_mp_s: 0x102A9090
float CG_FadeHudMenu(const CgDvar &dvar, int32_t startTime)
{
    if (!cgv.hud_enable.enabled || !cg.drawHud
        || (!cgv.cl_hudDrawsBehindUI.enabled && cgi.isHudBehindMenu()))
        return 0.0f;
    if (dvar.value == 0.0f)
        return 1.0f;
    if (!startTime)
        return 0.0f;
    constexpr int32_t fadeTime = 700;
    const int32_t left = SnapFloatToInt((float)(dvar.value * 1000.0)) - (cg.time - startTime); // CG_FadeColor, 0x102B3560
    if (left <= 0)
        return 0.0f;
    return left >= fadeTime ? 1.0f : (float)left / (float)fadeTime;
}

static bool HidesWeaponHud()
{
    return cg.predictedPlayerState.weapFlags & PWF_HIDES_WEAPON_HUD;
}

// ---- ammo ----

static bool HasWeapon(uint32_t weapon)
{
    return cg.predictedPlayerState.weapons[weapon >> 5] & (1u << (weapon & 31));
}

// jb_mp_s: 0x102867E0
static int32_t CG_GetHudWeapon()
{
    if (cg.weaponSelect >= (uint32_t)cgi.getNumWeapons() || !HasWeapon(cg.weaponSelect))
        return cg.predictedPlayerState.weapon;
    return (int32_t)cg.weaponSelect;
}

// Less than a fifth of what he can carry. jb_mp_s: 0x102A8E20
bool CG_IsReserveLow(int32_t weapon)
{
    if (!weapon)
        return false;
    const int32_t ammo = std::min(cgi.getTotalAmmoReserve(&cg.predictedPlayerState, weapon), MAX_SHOWN_AMMO);
    const int32_t max = std::min(cgi.getWeaponDef(weapon)->iMaxAmmo, MAX_SHOWN_AMMO);
    return max >= 0 && max * 0.2000000029802322 >= ammo;
}

// jb_mp_s: 0x102A88A0
bool CG_IsClipLow(int32_t weapon)
{
    const WeaponDef *const weapDef = cgi.getWeaponDef(weapon);
    if (!weapon || weapDef->bClipOnly)
        return false;
    const int32_t ammo = cg.predictedPlayerState.ammoclip[weapDef->iClipIndex];
    const int32_t size = std::min(weapDef->iClipSize, MAX_SHOWN_AMMO);
    return ammo >= 0 && size > 0 && size * 0.3300000131130219 >= std::min(ammo, MAX_SHOWN_AMMO);
}

// The ammo that is not in the weapon. jb_mp_s: 0x102A9420
static void CG_DrawPlayerAmmoValue(const OwnerDrawText &text, const float *color)
{
    const float alpha = CG_FadeHudMenu(cgv.hud_fade_ammodisplay, cg.ammoFadeTime);
    if (alpha == 0.0f || cg.predictedPlayerState.pm_type >= PM_DEAD)
        return;
    int32_t weapon = (int32_t)cg.weaponSelect;
    if (!(cg.nextSnap->ps.otherFlags & 4) || weapon >= cgi.getNumWeapons())
        weapon = cg_entities[cg.nextSnap->ps.clientNum].nextState.weapon;
    if (!weapon || cgi.getWeaponDef(weapon)->weapClass == WEAPCLASS_PHONE)
        return;
    const int32_t ammo = cgi.getTotalAmmoReserve(&cg.predictedPlayerState, weapon);
    if (ammo < 0)
        return;
    char number[16];
    std::snprintf(number, sizeof(number), "%3i", std::min(ammo, MAX_SHOWN_AMMO));
    float drawn[4];
    Vec3Copy(CG_IsReserveLow(CG_GetHudWeapon()) ? s_lowAmmoColor : color, drawn);
    drawn[3] = alpha;
    text.Draw(number, text.rect.x, text.rect.y, drawn);
}

// One picture for each round of the clip; those that were fired are dark.
static void DrawRounds(float x, float y, float width, float height, float step, int32_t ammo, int32_t clipSize,
    float *color, Material *material)
{
    for (int32_t i = 0; i < clipSize; ++i, x += step)
    {
        if (i == ammo)
            color[0] = color[1] = color[2] = 0.30000001f;
        cgi.drawStretchPic(x, y, width, height, color, material);
    }
}

// The belt of a machine gun: rows of twenty that go to and fro. jb_mp_s: 0x102877D0
static void DrawBelt(float x, float y, int32_t ammo, int32_t clipSize, float *color)
{
    constexpr float width = 8.0f, height = 4.0f, rowStep = -2.0f;
    float step = width;
    y += (float)(clipSize / 20) * (height * 0.5f);
    for (int32_t i = 0; i < clipSize; ++i)
    {
        if (i == ammo)
            color[0] = color[1] = color[2] = 0.30000001f;
        if (i % 20 == 0)
        {
            step = -step;
            x -= step;
            y += rowStep;
        }
        cgi.drawStretchPic(x, y, width, height, color, cgMedia.ammoCounterBeltBullet);
        x -= step;
    }
}

// Goes to red and back while the clip is low. jb_mp_s: 0x102866F0
static void PulseLowClip(int32_t weapon, float *color)
{
    if (!CG_IsClipLow(weapon))
    {
        cg.lastClipFlashTime = cg.time;
        return;
    }
    const float red = (float)(std::sin((cg.time - cg.lastClipFlashTime) / 125.6637096405029) * 0.5 + 0.5);
    color[0] = (float)((1.0 - color[0]) * red + color[0]);
    color[1] = (float)((0.300000011920929 - color[1]) * red + color[1]);
    color[2] = (float)((0.300000011920929 - color[2]) * red + color[2]);
}

// ammoCounterClip of a weapon
enum ammoCounterClipType_t : int32_t
{
    AMMO_COUNTER_CLIP_NONE = 0,
    AMMO_COUNTER_CLIP_MAGAZINE = 1,
    AMMO_COUNTER_CLIP_SHORTMAGAZINE = 2,
    AMMO_COUNTER_CLIP_SHOTGUN = 3,
    AMMO_COUNTER_CLIP_ROCKET = 4,
    AMMO_COUNTER_CLIP_BELTFED = 5,
    AMMO_COUNTER_CLIP_ALTWEAPON = 6,
};

// jb_mp_s: 0x10287E30, 0x10287D50
static void CG_DrawPlayerWeaponAmmoClipGraphic(const rectDef_s &rect, const float *baseColor)
{
    float color[4];
    Vec3Copy(baseColor, color);
    color[3] = CG_FadeHudMenu(cgv.hud_fade_ammodisplay, cg.ammoFadeTime);
    if (color[3] == 0.0f || HidesWeaponHud())
        return;
    int32_t weapon = CG_GetHudWeapon();
    if (!weapon || cgi.getWeaponDef(weapon)->weapClass == WEAPCLASS_PHONE)
        return;
    float x = rect.x, y = rect.y, w = rect.w, h = rect.h;
    cgi.applyRect(&x, &y, &w, &h, rect.horzAlign, rect.vertAlign);

    const WeaponDef *weapDef = cgi.getWeaponDef(weapon);
    if (weapDef->ammoCounterClip == AMMO_COUNTER_CLIP_ALTWEAPON)
    {
        if (!weapDef->altWeaponIndex)
        {
            cgi.printWarning(17, CG_va("Weapon \"%s\" ammoCounterClip property is set to \"AltWeapon\", but it has no "
                "alternate weapon.\n", weapDef->szInternalName));
            return;
        }
        const char *const name = weapDef->szInternalName;
        weapon = weapDef->altWeaponIndex;
        weapDef = cgi.getWeaponDef(weapon);
        if (weapDef->ammoCounterClip == AMMO_COUNTER_CLIP_ALTWEAPON)
        {
            cgi.printWarning(17, CG_va("Weapon \"%s\" and it's altweapon \"%s\" both have their ammoCounterClip "
                "property set to \"AltWeapon\".\n", name, weapDef->szInternalName));
            return;
        }
    }
    const int32_t ammo = cg.predictedPlayerState.ammoclip[weapDef->iClipIndex];
    const int32_t size = weapDef->iClipSize;
    if (weapDef->ammoCounterClip != AMMO_COUNTER_CLIP_NONE)
        PulseLowClip(weapon, color);
    // The sizes are real pixels, whatever the resolution.
    switch (weapDef->ammoCounterClip)
    {
    case AMMO_COUNTER_CLIP_MAGAZINE: // 0x10287C60
        DrawRounds(x, y, 4.0f, 8.0f, 4.0f, ammo, size, color, cgMedia.ammoCounterBullet);
        break;
    case AMMO_COUNTER_CLIP_SHORTMAGAZINE: // 0x10287B70
        DrawRounds(x, y, 16.0f, 8.0f, 20.0f, ammo, size, color, cgMedia.ammoCounterRifleBullet);
        break;
    case AMMO_COUNTER_CLIP_SHOTGUN: // 0x10287A80
        DrawRounds(x, y, 16.0f, 8.0f, 20.0f, ammo, size, color, cgMedia.ammoCounterShotgunShell);
        break;
    case AMMO_COUNTER_CLIP_ROCKET: // 0x10287990
        DrawRounds(x, y, 32.0f, 16.0f, 40.0f, ammo, size, color, cgMedia.ammoCounterRocket);
        break;
    case AMMO_COUNTER_CLIP_BELTFED:
        DrawBelt(x, y, ammo, size, color);
        break;
    default:
        break;
    }
}

// jb_mp_s: 0x10287160
static void CG_DrawPlayerWeaponIcon(const rectDef_s &rect, const float *baseColor)
{
    if (HidesWeaponHud())
        return;
    float color[4];
    Vec3Copy(baseColor, color);
    color[3] = CG_FadeHudMenu(cgv.hud_fade_ammodisplay, cg.ammoFadeTime);
    const int32_t weapon = CG_GetHudWeapon();
    if (color[3] == 0.0f || !weapon)
        return;
    const WeaponDef *const weapDef = cgi.getWeaponDef(weapon);
    if (weapDef->weapClass != WEAPCLASS_PHONE)
    {
        cgi.drawPicFlipST(rect.x, rect.y, rect.w, rect.h, 0.0f, 1.0f, 1.0f, 0.0f, rect.horzAlign, rect.vertAlign, color,
            weapDef->ammoCounterIcon);
    }
}

// The name of the weapon, or how it fires for a time after that was changed. jb_mp_s: 0x102869B0
static void CG_DrawPlayerWeaponName(const OwnerDrawText &text, const float *color)
{
    static const char *const fireTypes[] = { "MPWEAPON_FIRETYPE_FULLAUTO", "MPWEAPON_FIRETYPE_SINGLESHOT",
        "MPWEAPON_FIRETYPE_BURSTFIRE2", "MPWEAPON_FIRETYPE_BURSTFIRE3", "MPWEAPON_FIRETYPE_BURSTFIRE4" };
    const playerState_t &ps = cg.predictedPlayerState;
    if (cgi.getWeaponDef(ps.weapon)->weapClass == WEAPCLASS_PHONE || cg.sprintFadeTime || HidesWeaponHud())
        return;
    const int32_t weapon = CG_GetHudWeapon();
    const int32_t changeTime = cg.weaponSelectionBlocked;
    if (cg.time - changeTime < 75 || !weapon)
        return;
    if (!changeTime || cg.time > changeTime + 2500)
    {
        if (const char *const name = cg_weaponsArray[weapon].translatedDisplayName)
            text.Draw(name, text.rect.x, text.rect.y, color);
        return;
    }
    float faded[4];
    Vec3Copy(color, faded);
    faded[3] = CG_FadeHudMenu(cgv.hud_fade_ammodisplay, cg.ammoFadeTime); // jb_mp_s: 0x10286860
    if (faded[3] == 0.0f || cgi.getWeaponDef(weapon)->weapClass == WEAPCLASS_PHONE)
        return;
    if (cg.weaponSelectTime + 2000 < cg.time)
        faded[3] = (float)((changeTime + 2500.0 - cg.time) / 500.0 * faded[3]);
    text.Draw(cgi.localize(fireTypes[std::clamp(ps.curFireType, 0, 4)]), text.rect.x, text.rect.y, faded);
}

// ---- grenades and gadgets ----

// The off-hand weapon with this place in the row of those he has; 0: none. jb_mp_s: 0x10285920
static int32_t CG_GetOffhandWeapon(int32_t place)
{
    for (int32_t i = 1; i < cgi.getNumWeapons(); ++i)
    {
        if (cgi.getWeaponDef(i)->inventoryType == WEAPINVENTORY_OFFHAND && HasWeapon((uint32_t)i) && !place--)
            return i;
    }
    return 0;
}

static float CG_FadeOffhand()
{
    if (cg.predictedPlayerState.pm_type >= PM_DEAD || HidesWeaponHud())
        return 0.0f;
    return CG_FadeHudMenu(cgv.hud_fade_offhand, cg.offhandFadeTime);
}

// jb_mp_s: 0x10285C00
static void CG_DrawOffHandIcon(const rectDef_s &rect, int32_t place, const float *baseColor)
{
    float color[4];
    Vec3Copy(baseColor, color);
    color[3] = CG_FadeOffhand();
    const int32_t weapon = CG_GetOffhandWeapon(place);
    if (color[3] == 0.0f || !weapon)
        return;
    const WeaponDef *const weapDef = cgi.getWeaponDef(weapon);
    DrawPicInRect(rect, rect.x, rect.y, rect.w, rect.h, color,
        cg.equippedOffHand == weapon ? weapDef->ammoCounterIcon : weapDef->hudIcon);
}

// jb_mp_s: 0x10285A80
static void CG_DrawOffHandAmmo(const OwnerDrawText &text, int32_t place, const float *baseColor)
{
    const float alpha = CG_FadeOffhand();
    const int32_t weapon = CG_GetOffhandWeapon(place);
    if (alpha == 0.0f || !weapon)
        return;
    const int32_t ammo = cg.predictedPlayerState.ammoclip[cgi.getWeaponDef(weapon)->iClipIndex];
    float color[4];
    Vec3Copy(ammo ? baseColor : s_lowAmmoColor, color);
    color[3] = cg.equippedOffHand == weapon ? alpha : (float)(alpha - 0.5);
    text.Draw(CG_va("%i", ammo), text.rect.x, text.rect.y, color);
}

// Of the Client mod, whose menu item asks for it: the stock menus have none with owner draw 123, so what the DLL draws
// there (0x10286DB0) is never seen.
static void CG_DrawReloadHint(const OwnerDrawText &text)
{
    const playerState_t &ps = cg.predictedPlayerState;
    if (!cgv.cg_reloadHint.enabled
        || (ps.weaponstate >= WEAPON_RELOADING && ps.weaponstate <= WEAPON_RELOAD_END) || ps.pm_type >= PM_DEAD)
        return;
    const float alpha = CG_FadeHudMenu(cgv.hud_fade_ammodisplay, cg.ammoFadeTime);
    const int32_t weapon = CG_GetHudWeapon();
    if (alpha == 0.0f || !weapon)
        return;
    const WeaponDef *const weapDef = cgi.getWeaponDef(weapon);
    const int32_t clip = ps.ammoclip[weapDef->iClipIndex];
    if (weapDef->iClipSize <= 1 || weapDef->bClipOnly || clip < 0
        || (float)std::min(weapDef->iClipSize, 999) * 0.33000001f < (float)std::min(clip, 999)) // 0x102A88A0
        return;
    char hint[300];
    float color[4] = { 1.0f, 1.0f, 1.0f, alpha };
    if (ps.ammo[weapDef->iAmmoIndex] > 0)
    {
        char key[256];
        if (!cgi.getKeyBindingText(0, "+reload", key, true))
            cgi.getKeyBindingText(0, "+usereload", key, true);
        std::snprintf(hint, sizeof(hint), "%s Reload", key);
    }
    else if (clip > 0)
    {
        std::snprintf(hint, sizeof(hint), "LOW AMMO");
        color[2] = 0.0f;
        const int32_t phase = cg.time & 1023;
        color[3] *= (float)((phase <= 512 ? phase : 1024 - phase) + 512) / 1024.0f;
    }
    else
    {
        std::snprintf(hint, sizeof(hint), "NO AMMO");
        color[1] = color[2] = 0.0f;
    }
    text.Draw(hint, text.rect.x + (text.rect.w - (float)text.Width(hint)) * 0.5f, text.rect.y + text.rect.h, color);
}

// ---- stance, health and sprint ----

// SUQOS: DEVIATION - the Client mod has a picture for each team, in common_consolation.
static Material *GetModProneMaterial(int32_t team)
{
    static const char *const names[] = { "qos_stance_prone", "qos_stance_prone_mi6", "qos_stance_prone_org" };
    return DB_IsZoneLoaded("common_consolation")
        ? (Material *)DB_FindXAssetHeader(ASSET_TYPE_MATERIAL, names[team], false) : nullptr;
}

static Material *CG_GetStanceMaterial()
{
    const int32_t team = std::clamp(cgv.hud_stance_team_index.integer, 0, 2);
    if (cg.lastStance & PMF_PRONE)
    {
        Material *const material = GetModProneMaterial(team);
        return material ? material : cgMedia.stanceMaterials[6];
    }
    return cgMedia.stanceMaterials[cg.lastStance & PMF_DUCKED ? 3 + team : team];
}

// The keys that lead to the other stances, beside the figure for three seconds. jb_mp_s: 0x102A9D30
static void CG_DrawStanceHintPrints(const OwnerDrawText &text, float x, const float *baseColor, float fadeAlpha)
{
    // The command from each stance (standing, crouching, lying) to each other
    static const char *const commands[3][3] = {
        { nullptr, "lowerstance", nullptr },
        { "raisestance", nullptr, "lowerstance" },
        { nullptr, "raisestance", nullptr },
    };
    static const char *const hints[3] = { "PLATFORM_STANCEHINT_STAND", "PLATFORM_STANCEHINT_CROUCH",
        "PLATFORM_STANCEHINT_PRONE" };
    const char *const *const row = commands[cg.lastStance & PMF_PRONE ? 2 : cg.lastStance & PMF_DUCKED ? 1 : 0];
    char keys[3][KEY_TEXT_SIZE];
    bool isBound[3] = {};
    int32_t count = 0;
    for (int32_t i = 0; i < 3; ++i)
    {
        isBound[i] = row[i] && cgi.getKeyBindingText(0, row[i], keys[i], true);
        count += isBound[i];
    }
    const float height = text.LineHeight();
    float y = (float)(text.rect.h * 0.5 + text.rect.y - 1.5);
    if (count == 1)
        y = (float)(height * 0.5 + y);
    else if (count == 3)
        y = (float)(y - (height * 0.5 + 1.5));

    const int32_t left = cg.lastStanceChangeTime - cg.time + 3000;
    float color[4];
    Vec3Copy(baseColor, color);
    color[3] = std::min(left <= 1000 ? (float)(left * 0.001000000047497451) : 1.0f, fadeAlpha);
    for (int32_t i = 0; i < 3; ++i)
    {
        if (!isBound[i])
            continue;
        text.Draw(cgi.replaceConversion(cgi.localize(hints[i]), keys[i]), text.rect.w + x, y, color);
        y = (float)(height + 1.5 + y);
    }
}

// The figure fills up with the health. jb_mp_s: 0x102AC190
static void CG_DrawPlayerStance(const OwnerDrawText &text, const float *baseColor)
{
    const float alpha = CG_FadeHudMenu(cgv.hud_fade_stance, cg.stanceFadeTime);
    if (alpha == 0.0f)
        return;
    rectDef_s rect = text.rect;
    const int32_t stance = (int32_t)(cg.predictedPlayerState.pm_flags & (PMF_PRONE | PMF_DUCKED));
    if (!cgv.cg_hudStanceHintPrints.enabled)
        cg.lastStanceChangeTime = 0;
    else if (cg.lastStance != stance)
        cg.lastStanceChangeTime = cg.time;
    cg.lastStance = stance;
    const float x = (float)((cgv.compassSize.value - 1.0) * cgs.compassWidth * 0.699999988079071 + rect.x);
    float color[4];
    Vec3Copy(baseColor, color);
    color[3] = 1.0f;

    if (cg.predictedPlayerState.pm_flags & PMF_NO_PRONE && cg.proneBlockedEndTime < cg.time)
        cg.proneBlockedEndTime = cg.time + 1500;
    if (cg.proneBlockedEndTime > cg.time)
    {
        const bool byWeapon = cgi.getWeaponDef(cg.predictedPlayerState.weapon)->blocksProne;
        const char *const blocked = cgi.localize(byWeapon ? "CGAME_PRONE_BLOCKED_WEAPON" : "CGAME_PRONE_BLOCKED");
        const float turn = (float)((cg.proneBlockedEndTime - cg.time) / 1500.0 * 540.0 * DEG_TO_RAD);
        color[3] = std::fabs(std::sin(turn));
        cgi.drawText(blocked, 0x7FFFFFFF, text.font, -(float)text.Width(blocked) * 0.5f, cgv.cg_hudProneY.value, 7, 3,
            text.scale, color, text.style);
    }
    if (cgv.cg_hudStanceHintPrints.enabled && cg.lastStanceChangeTime + 3000 > cg.time)
        CG_DrawStanceHintPrints(text, x, baseColor, alpha);

    // The dark figure behind. jb_mp_s: 0x102AB870
    color[3] = cgv.cg_healthBackgroundTransparency.value * alpha;
    Material *const material = CG_GetStanceMaterial();
    if (cg.lastStance & PMF_PRONE && material != cgMedia.stanceMaterials[6])
        rect.y += rect.h * (cgv.hud_stance_team_index.integer == 2 ? 38.0f : 33.0f) / 128.0f; // the figure ends higher
    DrawPicInRect(rect, x, rect.y, rect.w, rect.h, color, material);
    if (cg.lastStanceChangeTime + 1000 > cg.time)
    {
        float flash[4];
        Vec3Copy(cgv.cg_hudStanceFlash.vector, flash);
        flash[3] = std::min((float)((cg.lastStanceChangeTime - cg.time + 1000) / 1000.0 * 0.800000011920929), alpha);
        DrawPicInRect(rect, x, rect.y, rect.w, rect.h, flash, cgMedia.stanceMaterials[7]);
    }

    // What is left of the health, from below. jb_mp_s: 0x102AB6C0
    const playerState_t &ps = cg.nextSnap->ps;
    float health = 0.0f;
    if (ps.stats[STAT_HEALTH] && ps.stats[STAT_MAX_HEALTH] && ps.pm_type < PM_DEAD)
        health = ClampFloat((float)ps.stats[STAT_HEALTH] / (float)ps.stats[STAT_MAX_HEALTH], 0.0f, 1.0f);
    const CgDvar &lifeColor = health < 0.33000001f ? cgv.cg_healthLowLifeColor
        : health < 0.66000003f                     ? cgv.cg_healthMidLifeColor
                                                   : cgv.cg_healthHighLifeColor;
    Vec3Copy(lifeColor.vector, color);
    color[3] = alpha;
    if (cg.lastStance & PMF_DUCKED)
        health = (float)(health * 0.578125); // so high is the crouching figure
    if (!material)
        return;
    const float height = rect.h * health;
    float left = x, top = rect.h - height + rect.y, w = rect.w, h = height;
    cgi.applyRect(&left, &top, &w, &h, rect.horzAlign, rect.vertAlign);
    cgi.drawStretchPicST(left, top, w, h, 0.0f, 1.0f - health, 1.0f, 1.0f, color, material);
}

// jb_mp_s: 0x102ABC80
static void CG_DrawPlayerSprintMeter(const rectDef_s &rect, const float *baseColor, Material *material)
{
    const playerState_t &ps = cg.predictedPlayerState;
    if (ps.pm_type >= PM_DEAD)
        return;
    const float seconds = cgi.getSprintTime(&ps);
    const float maxTime = (float)(cgi.getWeaponDef(ps.weapon)->sprintDurationScale * (seconds * 1000.0));
    const float left = (float)cgi.getSprintLeft(&ps, cg.time) / maxTime;
    if (left != 1.0f)
        cg.sprintFadeTime = cg.time + 850;
    else if (!cg.sprintFadeTime)
        return;
    float fade = (float)(1.0 - (cg.time - cg.sprintFadeTime) / (cgv.hud_fade_sprint.value * 1000.0));
    if (fade <= 0.0f)
    {
        cg.sprintFadeTime = 0;
        cg.sprintFullSoundTime = 0;
        return;
    }
    fade = std::min(fade, 1.0f);
    if (!material)
        material = cgMedia.whiteMaterial;
    const float width = rect.w * left;
    float color[4];
    Vec3Copy(baseColor, color);
    color[3] = baseColor[3] * fade;
    const auto draw = [&](float x, float w, const float *drawn) {
        float y = rect.y, h = rect.h;
        cgi.applyRect(&x, &y, &w, &h, rect.horzAlign, rect.vertAlign);
        cgi.drawStretchPicST(x, y, w, h, 0.0f, 0.0f, left, 1.0f, drawn, material);
    };
    const auto blink = [&] {
        cg.sprintBlink = (uint8_t)((cg.sprintBlink + 1) % 8);
        if (cg.sprintBlink > 4)
            color[3] *= 0.5f;
    };
    const bool dashes = ps.coverState.flags & COVER_MODE_DASH;
    if (dashes || left == 1.0f)
    {
        if (!dashes && fade == 1.0f)
        {
            // Full again
            if (!cg.sprintFullSoundTime || cg.time > cg.sprintFullSoundTime)
            {
                cgi.playSound(cg.nextSnap->ps.clientNum, cg.nextSnap->ps.origin, cgSounds.dashBlink);
                cg.sprintFullSoundTime = cg.time + 200;
            }
            blink();
        }
        draw(rect.x, width, color);
        return;
    }
    const float dim[4] = { color[0], color[1], color[2], (float)(left * 0.5 * color[3]) };
    draw(rect.x, width - 8.0f, dim);
    blink();
    draw(width + rect.x - 4.0f, 4.0f, color);
}

// ---- hints ----

// The text of the first of these commands that has a key. localClientNum is always 0 here.
static const char *GetKeyText(std::initializer_list<const char *> commands, bool colored = true)
{
    static char s_text[KEY_TEXT_SIZE];
    for (const char *const command : commands)
    {
        if (cgi.getKeyBindingText(0, command, s_text, colored))
            break;
    }
    return s_text;
}

static const char *GetKeyHint(const char *reference, std::initializer_list<const char *> commands, bool colored = true)
{
    return cgi.replaceConversion(cgi.localize(reference), GetKeyText(commands, colored));
}

// The text that a script gave a usable thing. jb_mp_s: 0x102A9C50
static const char *CG_GetUseString()
{
    const char *const hint = CG_ConfigString(CS_HINT_STRINGS + cg.cursorHintString);
    if (!hint || !*hint)
        return nullptr;
    char key[KEY_TEXT_SIZE];
    if (!cgi.getKeyBindingText(0, "+use", key, true) && !cgi.getKeyBindingText(0, "+usereload", key, true))
        strncpy_s(key, cgi.localize("KEY_USE"), _TRUNCATE);
    return cgi.replaceConversion(cgi.localizeMessage(hint, "Hint String"), key);
}

constexpr int32_t HINT_NOICON = 1;
constexpr int32_t HINT_QUICKKILL = 4; // my name
constexpr int32_t HINT_WEAPONS = 23;  // plus the weapon

// jb_mp_s: CG_GetWeaponUseString
static const char *CG_GetWeaponUseString(int32_t weapon)
{
    const WeaponDef *const weapDef = cgi.getWeaponDef(weapon);
    const weapInventoryType_t type = weapDef->inventoryType;
    const char *reference = "HINT_PICKUPNEWWEAPON";
    if (type == WEAPINVENTORY_PRIMARY || type == 4 || type == 5)
    {
        if (cgi.areWeaponsFull(&cg.predictedPlayerState, weapon))
            reference = "HINT_SWAPWEAPONS";
    }
    else if (weapDef->bCanThrowBack)
    {
        reference = "HINT_THROWBACKGRENADE";
    }
    else if (weapDef->bCanReclaim)
    {
        reference = "HINT_RECLAIMGRENADE";
    }
    const char *const name = cg_weaponsArray[weapon].translatedDisplayName;
    return cgi.replaceConversion(cgi.localize(reference), name ? name : "");
}

// jb_mp_s: 0x102A8780
static void CG_UpdateCursorHints()
{
    const playerState_t &ps = cg.predictedPlayerState;
    if (ps.cursorHint)
    {
        cg.cursorHintTime = cg.time;
        cg.cursorHintFade = cgv.cg_hintFadeTime.integer;
        cg.cursorHintIcon = ps.cursorHint;
        cg.cursorHintString = ps.cursorHintString;
    }
    cg.coverHint = cg.nextSnap->ps.coverHint;
}

// A ledge, a ladder or a pipe that can be reached. The second half of 0x102AA970
static void CG_DrawTraversalHint(const OwnerDrawText &text)
{
    const int32_t hint = Traversal_GetHint(&cg.predictedPlayerState);
    if (!hint || !(hint == TRAV_HINT_MANTLE ? cgv.cg_drawMantleHint.enabled : cgv.cg_drawLadderHint.enabled))
        return;
    std::string title;
    const char *press = "";
    Material *material = cgMedia.climbHint;
    switch (hint)
    {
    case TRAV_HINT_MANTLE:
    case TRAV_HINT_LEDGE_DASH:
        title = cgi.localize(hint == TRAV_HINT_MANTLE ? "HINT_MANTLE" : "HINT_LEDGE_JUMP");
        press = GetKeyHint("PLATFORM_PRESS", { "+gostand", "+gostand2", "+stance", "+stance2" });
        material = cgMedia.mantleHint;
        break;
    case TRAV_HINT_LADDER:
        title = cgi.localize("HINT_LADDER");
        press = GetKeyHint("PLATFORM_HOLD", { "+usereload", "+use" }, false);
        break;
    case TRAV_HINT_PIPE:
        title = cgi.localize("HINT_PIPE");
        press = GetKeyHint("PLATFORM_PRESS", { "+usereload", "+use" });
        break;
    default:
        material = cgMedia.mantleHint;
        break;
    }
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    const rectDef_s &rect = text.rect;
    if (title.empty())
        return DrawPicInRect(rect, rect.x - rect.w * 0.5f, rect.y, rect.w, rect.h, white, material);
    text.DrawCentered(title.c_str(), 0.0f, text.LineHeight() * 0.5f + rect.y, white);
    DrawPicInRect(rect, rect.w * -0.5f, rect.y - rect.h - rect.h * 0.5f + 5.0f, rect.w, rect.h, white, material);
    if (*press)
        text.DrawCentered(press, 0.0f, rect.h * 0.5f + rect.y, white);
}

// What can be used, taken or thrown back here. jb_mp_s: 0x102AA970
static void CG_DrawCursorhint(const OwnerDrawText &text)
{
    if (cgv.cl_match_warmup.integer || (!cgv.cg_cursorHints.integer && !cgv.cg_drawMantleHint.enabled))
        return;
    CG_UpdateCursorHints();
    if (cgv.cl_paused.integer)
        return;
    const int32_t left = cg.cursorHintFade - (cg.time - cg.cursorHintTime);
    if (cgv.cg_cursorHints.integer && (!cg.cursorHintTime || left <= 0))
        cg.cursorHintIcon = 0;
    if (!cgv.cg_cursorHints.integer || !cg.cursorHintIcon)
    {
        CG_DrawTraversalHint(text);
        return;
    }
    float color[4] = { 1.0f, 1.0f, 1.0f, std::min((float)left / 100.0f, 1.0f) };
    const float wave = (float)(std::sin((float)(cg.time / 150.0)) * 0.5 + 0.5);
    float pulse = 0.0f;
    if (cgv.cg_cursorHints.integer == 3)
        color[3] *= wave;
    else if (cgv.cg_cursorHints.integer == 2)
        pulse = (float)((cg.cursorHintTime % 1000) / 100.0);
    else if (cgv.cg_cursorHints.integer == 1)
        pulse = wave * 10.0f;
    const float halfPulse = pulse * 0.5f;

    const rectDef_s &rect = text.rect;
    const int32_t icon = cg.cursorHintIcon;
    const float textY = text.LineHeight() * 0.5f + rect.y;
    if (icon == HINT_NOICON)
    {
        const char *const hint = cg.cursorHintString >= 0 ? CG_GetUseString() : nullptr;
        if (hint && *hint)
            text.DrawCentered(hint, pulse, textY, color);
        return;
    }
    char title[1024] = "", press[1024] = "";
    const auto set = [](char (&out)[1024], const char *from) { std::snprintf(out, sizeof(out), "%s", from ? from : ""); };
    if (icon == HINT_QUICKKILL)
    {
        set(title, cgi.localize("HINT_QUICKKILL"));
        set(press, GetKeyHint("PLATFORM_PRESS", { "+melee", "+melee_breath", "+melee_qk", "+melee_qk_coverexit" }));
    }
    Material *const material = icon <= (int32_t)std::size(cgMedia.hintMaterials) ? cgMedia.hintMaterials[icon - 1] : nullptr;
    if (!material)
        return;
    float widthScale = 1.0f, heightScale = 1.0f, shift = 0.0f;
    if (icon > HINT_WEAPONS)
    {
        const int32_t weapon = icon - HINT_WEAPONS;
        if (weapon >= cgi.getNumWeapons())
            return;
        const WeaponDef *const weapDef = cgi.getWeaponDef(weapon);
        if (weapDef->hudIcon && weapDef->hudIconRatio)
        {
            widthScale = 2.0f;
            shift = rect.w * -0.5f;
            heightScale = weapDef->hudIconRatio == 1 ? 1.0f : 0.5f;
        }
        if (weapDef->weapClass != WEAPCLASS_TURRET)
            set(title, CG_GetWeaponUseString(weapon));
        else if (cg.cursorHintString >= 0)
            set(title, CG_GetUseString());
        if (weapDef->bCanThrowBack)
            set(press, GetKeyHint("PLATFORM_PRESS", { "+frag" }));
        else if (weapDef->bCanReclaim)
            return;
        else
            set(press, GetKeyHint("PLATFORM_PRESS", { "+use", "+usereload" }));
    }
    else
    {
        if (cg.cursorHintString >= 0)
        {
            set(title, CG_GetUseString());
        }
        else if (icon >= 17 && icon <= 22) // cover
        {
            if (icon == 19 || icon == 20)
            {
                if (!cgv.hud_showCoverCornerHint.enabled)
                    return;
                set(title, cgi.localize("HINT_COVER_CORNER"));
            }
            else if (icon >= 21)
            {
                set(title, cgi.localize("HINT_COVER_DASH"));
            }
            char key[KEY_TEXT_SIZE];
            const bool hasKey = cgi.getKeyBindingText(0, "+cover2", key, true);
            if (!hasKey || icon >= 21)
                widthScale = 2.0f;
            if (hasKey)
                set(press, cgi.replaceConversion(cgi.localize("PLATFORM_PRESS"), key));
            else
                set(press, GetKeyHint("PLATFORM_DOUBLETAP", { "+gostand" }, false));
        }
        if (icon >= 9 && icon <= 14)
            set(press, GetKeyHint("PLATFORM_PRESS", { "+use", "+usereload" }));
    }

    if (!title[0])
    {
        DrawPicInRect(rect, rect.x - (rect.w + halfPulse + shift) * 0.5f, rect.y - halfPulse * heightScale,
            rect.w * widthScale + pulse, rect.h * heightScale + pulse, color, material);
        return;
    }
    text.DrawCentered(title, pulse, textY, color);
    const float height = rect.h * heightScale;
    const float width = rect.w * widthScale + pulse;
    DrawPicInRect(rect, width * -0.5f, rect.y - height - rect.h * 0.5f + 5.0f, width, height + pulse, color, material);
    if (press[0])
        text.DrawCentered(press, pulse, rect.h * 0.5f + rect.y, color);
}

// What the cover key does here. jb_mp_s: 0x102A9870
static void CG_DrawCoverHint(const OwnerDrawText &text)
{
    const char *hint;
    switch (cg.coverHint)
    {
    case 17:
        hint = GetKeyHint("HINT_COVER_ENTER", { "+cover2", "+cover" }, false);
        break;
    case 19:
    case 20:
        hint = GetKeyHint("HINT_COVER_CORNER", { "+gostand", "+cover2" });
        break;
    case 21:
        hint = cg.predictedPlayerState.coverState.flags & COVER_IN_COVER
            ? GetKeyHint("HINT_COVER_DASH", { "+gostand", "+cover2" })
            : GetKeyHint("HINT_COVER_DASH", { "+cover2", "+cover" });
        break;
    case 22:
        hint = GetKeyHint("HINT_COVER_COPLANER", { "+gostand", "+cover2" });
        break;
    default:
        return;
    }
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    if (hint && *hint)
        text.DrawCentered(hint, 0.0f, text.rect.h * 0.5f + text.rect.y + 10.0f, white);
}

// jb_mp_s: 0x102A96C0
static void CG_DrawHoldBreathHint(const OwnerDrawText &text)
{
    const playerState_t &ps = cg.predictedPlayerState;
    const WeaponDef *const weapDef = cgi.getWeaponDef(CG_GetViewmodelWeapon(&ps));
    if (!cgv.cg_drawBreathHint.enabled || ps.weapFlags & 0x10000 || !weapDef->overlayReticle
        || weapDef->weapClass == WEAPCLASS_ITEM || ps.fWeaponPosFrac != 1.0f)
        return;
    // jb_mp_s: 0x101FE0E0
    const uint32_t cover = ps.coverState.flags;
    if (cover & COVER_IN_COVER && (!(cover & 0x740) || cover & 0x10000000 || ps.coverState.layerFlags & 8)
        && (cover & 0x8000800) != 0x8000800)
        return;
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    const char *const hint = GetKeyHint("PLATFORM_HOLD_BREATH_2", { "+melee_qk" });
    text.Draw(hint, text.rect.w + text.rect.x - (float)text.Width(hint) - 10.0f, text.rect.y - 40.0f, white);
}

// ---- for debugging ----

// jb_mp_s: 0x102AB560
static void CG_DrawPhoneMode(const OwnerDrawText &text)
{
    static const char *const modes[] = { "Minimap", "Camera", "Boom Mic", "Flash Drive", "Objectives", "Video Call",
        "Mech Lockpick", "Elec Lockpick", "n/a", "Full Map" };
    if (!cgv.debug_phone.enabled)
        return;
    const char *line;
    if ((int32_t)cg.weaponLatestPrimaryIdx == cgi.getWeaponIndexForName("taser_mp"))
    {
        line = CG_va("Phone: Weapon=%s", "taser");
    }
    else if ((int32_t)cg.weaponLatestPrimaryIdx == cgi.getWeaponIndexForName("phone_mp"))
    {
        const uint32_t mode = (uint32_t)cg.phoneModeState;
        line = CG_va("Phone: Weapon=%s, Mode=%s", "phone", mode < std::size(modes) ? modes[mode] : "n/a");
    }
    else
    {
        return;
    }
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    text.Draw(line, text.rect.x, text.rect.y, white);
}

// jb_mp_s: 0x102A9110
static void CG_DrawPlayerType(const OwnerDrawText &text)
{
    static const char *const names[] = { "Default", "Default (Multiplayer)", "Default (Single Player)", "Agile Hero",
        "Sneaky Hero", "Strong Hero", "Balanced Hero", "Agile Villain", "Sneaky Villain", "Strong Villain",
        "Balanced Villain" };
    if (!cgv.debug_player_types.enabled)
        return;
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    const uint32_t type = (uint32_t)cgi.getPlayerType();
    text.Draw(CG_va("%s: %s", "Current Player Type", type < std::size(names) ? names[type] : "Default"), text.rect.x,
        text.rect.y, white);
}

// ---- all ----

// The menus call it through ui_import.h with the numbers from 5 to 179. jb_mp_s: 0x102AC4E0
void CG_OwnerDraw(int32_t localClientNum, const rectDef_s &rect, const rectDef_s &parentRect, int32_t ownerDraw,
    float textScale, Font_s *font, const float *color, Material *material, int32_t textStyle)
{
    if (!cg.nextSnap)
        return;
    if (ownerDraw >= 170 && ownerDraw <= 177 && cg.inKillCam)
        return;
    float compassColor[4] = { color[0], color[1], color[2], color[3] };
    const OwnerDrawText text = { rect, font, textScale, textStyle };
    switch (ownerDraw)
    {
    case 5:
        CG_DrawPlayerAmmoValue(text, color);
        break;
    case 20:
        CG_DrawPlayerStance(text, color);
        break;
    case 71:
        CG_DrawHoldBreathHint(text);
        break;
    case 72:
        CG_DrawCursorhint(text);
        break;
    case 77:
        CG_DrawCoverHint(text);
        break;
    case 103:
    case 104:
    case 105:
    case 106:
    case 107:
        CG_DrawOffHandIcon(rect, ownerDraw - 103, color);
        break;
    case 108:
    case 109:
    case 110:
    case 111:
    case 112:
        CG_DrawOffHandAmmo(text, ownerDraw - 108, color);
        break;
    case 116:
        CG_DrawPlayerSprintMeter(rect, color, material);
        break;
    case 117:
        break;
    case 119:
        CG_DrawPlayerWeaponAmmoClipGraphic(rect, color);
        break;
    case 120:
        CG_DrawPlayerWeaponIcon(rect, color);
        break;
    case 122:
        CG_DrawPlayerWeaponName(text, color);
        break;
    case 123:
        CG_DrawReloadHint(text);
        break;
    case 150:
        CG_CompassDrawPlayer(COMPASS_TYPE_PARTIAL, parentRect, rect, material, compassColor);
        break;
    case 151:
        CG_CompassDrawPlayerBack(COMPASS_TYPE_PARTIAL, parentRect, rect, material, compassColor);
        break;
    case 152:
        CG_CompassDrawPlayerPointers(COMPASS_TYPE_PARTIAL, parentRect, rect, material, compassColor);
        break;
    case 155:
        CG_CompassDrawVehicles(ET_HELICOPTER, parentRect, rect, compassColor);
        break;
    case 156:
        CG_CompassDrawVehicles(ET_PLANE, parentRect, rect, compassColor);
        break;
    case 157:
        CG_CompassDrawFriendlies(COMPASS_TYPE_PARTIAL, parentRect, rect, compassColor);
        break;
    case 158:
        CG_CompassDrawPlayerMap(COMPASS_TYPE_PARTIAL, parentRect, rect, compassColor);
        break;
    case 170:
        CG_CompassDrawPlayerBack(COMPASS_TYPE_FULL, parentRect, rect, material, compassColor);
        break;
    case 171:
        CG_CompassDrawPlayerMap(COMPASS_TYPE_FULL, parentRect, rect, compassColor);
        break;
    case 172:
        CG_CompassDrawPlayerPointers(COMPASS_TYPE_FULL, parentRect, rect, material, compassColor);
        break;
    case 173:
        CG_CompassDrawPlayer(COMPASS_TYPE_FULL, parentRect, rect, material, compassColor);
        break;
    case 175:
        CG_CompassDrawFriendlies(COMPASS_TYPE_FULL, parentRect, rect, compassColor);
        break;
    case 176:
        CG_CompassDrawPlayerMapLocationSelector(parentRect, rect, compassColor);
        break;
    case 177:
        CG_CompassDrawPlayerMapBorder(parentRect, rect, material, compassColor);
        break;
    case 178:
        CG_DrawPlayerType(text);
        break;
    case 179:
        CG_DrawPhoneMode(text);
        break;
    case 266: // the talkers of the menus "amitalking" and "talkers": the PC game draws nothing for them
    case 267:
    case 268:
    case 269:
    case 270:
        break;
    default:
        CG_Unported(CG_va("owner draw %i", ownerDraw), 0x102AC4E0u + (uint32_t)ownerDraw);
        break;
    }
}

} // namespace qos
