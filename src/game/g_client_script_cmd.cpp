// The methods of players. The order is that of the DLL's table at 0x104B21B0.

#include "g_dvars.h"
#include "g_local.h"

#include "bgame/bg_math.h"
#include "bgame/bg_public.h"
#include "bgame/bg_weapons.h"
#include "universal/snap_float.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace qos
{

using namespace bg_math;

// jb_mp_s: 0x1019CF60, and the shorter check of the methods below
gentity_t *GetPlayerEntity(scr_entref_t entref)
{
    if (entref.classnum != SCR_CLASS_ENTITY)
        Scr_ObjectError("not an entity");
    gentity_t *const ent = &g_entities[entref.entnum];
    if (!ent->client)
        Scr_ObjectError(va("entity %i is not a player", entref.entnum));
    return ent;
}

static playerState_t &PlayerState(scr_entref_t entref)
{
    return GetPlayerEntity(entref)->client->ps;
}

static void SendReliable(scr_entref_t entref, const char *text)
{
    gi.sendServerCommand(entref.entnum, G_CMD_RELIABLE, text);
}

static const char *StringParam(uint32_t index)
{
    return SL_ConvertToString(Scr_GetConstString(index));
}

static bool HasWeapon(const playerState_t &ps, int32_t weapon)
{
    return BG_HasWeapon(&ps, weapon);
}

// ---- weapons ----

// jb_mp_s: 0x10161E20
static void PlayerCmd_giveWeapon(scr_entref_t entref)
{
    gentity_t *const ent = GetPlayerEntity(entref);
    const int32_t weapon = G_GetWeaponIndexForName(StringParam(0));
    const bool hadWeapon = HasWeapon(ent->client->ps, weapon);
    if (!G_GivePlayerWeapon(&ent->client->ps, weapon))
        return;
    gi.sendServerCommand(entref.entnum, G_CMD_CAN_IGNORE, va("%c \"%i\"", 'I', 1));
    G_InitializeAmmo(ent, weapon, hadWeapon);
}

// jb_mp_s: 0x101615E0
static void PlayerCmd_takeWeapon(scr_entref_t entref)
{
    playerState_t &ps = PlayerState(entref);
    gi.takePlayerWeapon(&ps, G_GetWeaponIndexForName(StringParam(0)));
}

// jb_mp_s: 0x10161A80
static void PlayerCmd_returnWeapon(scr_entref_t entref)
{
    playerState_t &ps = PlayerState(entref);
    if (G_GivePlayerWeapon(&ps, G_GetWeaponIndexForName(StringParam(0))))
        gi.sendServerCommand(entref.entnum, G_CMD_CAN_IGNORE, va("%c \"%i\"", 'I', 1));
}

static void TakeAllWeapons(playerState_t &ps)
{
    ps.weapon = 0;
    for (int32_t i = 1; i < gi.getNumWeapons(); ++i)
        gi.takePlayerWeapon(&ps, i);
}

// The phone stays. jb_mp_s: 0x101619A0
static void PlayerCmd_takeAllWeapons(scr_entref_t entref)
{
    playerState_t &ps = PlayerState(entref);
    TakeAllWeapons(ps);
    const int32_t phone = G_GetWeaponIndexForName("phone_mp");
    if (!phone)
        Scr_VerifyWeaponIndex(phone, "phone_mp");
    G_GivePlayerWeapon(&ps, phone);
}

// jb_mp_s: 0x1015E130
static void PlayerCmd_takeWeaponsAndPhone(scr_entref_t entref)
{
    TakeAllWeapons(PlayerState(entref));
}

// jb_mp_s: 0x1015E8A0
static void PlayerCmd_getCurrentWeapon(scr_entref_t entref)
{
    const gclient_t &client = *GetPlayerEntity(entref)->client;
    if (client.sess.sessionState != SESS_STATE_PLAYING || client.ps.weapon <= 0)
        Scr_AddString("none");
    else
        Scr_AddString(gi.getWeaponDef(client.ps.weapon)->szInternalName);
}

// jb_mp_s: 0x1015E820
static void PlayerCmd_getCurrentOffhand(scr_entref_t entref)
{
    const gclient_t &client = *GetPlayerEntity(entref)->client;
    if (client.sess.sessionState != SESS_STATE_PLAYING || client.ps.offHandIndex <= 0)
        Scr_AddString("none");
    else
        Scr_AddString(gi.getWeaponDef(client.ps.offHandIndex)->szInternalName);
}

// jb_mp_s: 0x1015F470
static void PlayerCmd_hasWeapon(scr_entref_t entref)
{
    const playerState_t &ps = PlayerState(entref);
    const int32_t weapon = G_GetWeaponIndexForName(StringParam(0));
    Scr_AddInt(weapon && HasWeapon(ps, weapon) ? 1 : 0);
}

// jb_mp_s: 0x101614A0
static void PlayerCmd_switchToWeapon(scr_entref_t entref)
{
    const playerState_t &ps = PlayerState(entref);
    const char *const name = StringParam(0);
    const int32_t weapon = G_GetWeaponIndexForName(name);
    if (!weapon)
        Scr_ParamError(0, va("unknown weapon '%s'", name));
    if (!HasWeapon(ps, weapon))
    {
        Scr_AddBool(false);
        return;
    }
    G_SelectWeaponIndex(entref.entnum, weapon);
    Scr_AddBool(true);
}

// jb_mp_s: 0x10161360
static void PlayerCmd_switchToOffhand(scr_entref_t entref)
{
    const playerState_t &ps = PlayerState(entref);
    const char *const name = StringParam(0);
    const int32_t weapon = G_GetWeaponIndexForName(name);
    if (!weapon)
        Scr_ParamError(0, va("unknown weapon '%s'", name));
    if (!HasWeapon(ps, weapon))
    {
        Scr_AddBool(false);
        return;
    }
    SendReliable(entref, va("%c %i", 'C', weapon));
    Scr_AddBool(true);
}

// jb_mp_s: 0x10161D60
static void PlayerCmd_giveStartAmmo(scr_entref_t entref)
{
    gentity_t *const ent = GetPlayerEntity(entref);
    const int32_t weapon = G_GetWeaponIndexForName(StringParam(0));
    if (weapon && HasWeapon(ent->client->ps, weapon))
        G_InitializeAmmo(ent, weapon, false);
}

// jb_mp_s: 0x10161B60
static void PlayerCmd_giveMaxAmmo(scr_entref_t entref)
{
    gentity_t *const ent = GetPlayerEntity(entref);
    const playerState_t &ps = ent->client->ps;
    const int32_t weapon = G_GetWeaponIndexForName(StringParam(0));
    if (!weapon || !HasWeapon(ps, weapon))
        return;
    const int32_t missing = BG_GetMaxAmmoForWeaponDef(&ps, gi.getWeaponDef(weapon)) - ps.ammo[gi.getWeaponDef(weapon)->iAmmoIndex];
    if (missing > 0)
        Add_Ammo(ent, weapon, missing, false);
}

static int32_t StockOf(const playerState_t &ps, const WeaponDef *weapDef)
{
    return weapDef->bClipOnly ? ps.ammoclip[weapDef->iClipIndex] : ps.ammo[weapDef->iAmmoIndex];
}

// 1 also for a weapon that he does not have. jb_mp_s: 0x10161200
static void PlayerCmd_getFractionStartAmmo(scr_entref_t entref)
{
    const playerState_t &ps = PlayerState(entref);
    const int32_t weapon = G_GetWeaponIndexForName(StringParam(0));
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    if (!HasWeapon(ps, weapon) || weapDef->iStartAmmo < 1)
    {
        Scr_AddFloat(1.0f);
        return;
    }
    const int32_t ammo = ps.ammo[weapDef->iAmmoIndex];
    Scr_AddFloat(ammo >= 1 ? (float)ammo / (float)weapDef->iStartAmmo : 0.0f);
}

// The test of the maximum is the wrong way round in the DLL: the result is 1 for every weapon that has one. No stock
// script uses it. jb_mp_s: 0x10161090
static void PlayerCmd_getFractionMaxAmmo(scr_entref_t entref)
{
    const playerState_t &ps = PlayerState(entref);
    const int32_t weapon = G_GetWeaponIndexForName(StringParam(0));
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    if (!HasWeapon(ps, weapon) || BG_GetMaxAmmoForWeaponDef(&ps, weapDef) || ps.ammo[weapDef->iAmmoIndex] < 1)
    {
        const bool isEmpty = HasWeapon(ps, weapon) && !BG_GetMaxAmmoForWeaponDef(&ps, weapDef);
        Scr_AddFloat(isEmpty ? 0.0f : 1.0f);
        return;
    }
    // SUQOS: DEVIATION - ammunition without a maximum: the DLL divides by 0 here.
    Scr_AddFloat(1.0f);
}
// jb_mp_s: 0x10161840
static void PlayerCmd_setSpawnWeapon(scr_entref_t entref)
{
    playerState_t &ps = PlayerState(entref);
    const int32_t weapon = G_GetWeaponIndexForName(StringParam(0));
    if (weapon >= gi.getNumWeapons() || !HasWeapon(ps, weapon))
        return;
    ps.weapon = weapon;
    ps.weaponstate = WEAPON_READY;
    ps.curFireType = gi.getWeaponDef(weapon)->fireType;
    ps.weaponold[weapon >> 5] |= 1u << (weapon & 31);
    Weapon_Changed(&ps, 0, weapon);
    if (Scr_GetNumParam() <= 1 || !Scr_GetInt(1))
        G_SelectWeaponIndex(entref.entnum, weapon);
}

// jb_mp_s: 0x10161720
static void PlayerCmd_dropItem(scr_entref_t entref)
{
    gentity_t *const ent = GetPlayerEntity(entref);
    const int32_t weapon = G_GetWeaponIndexForName(StringParam(0));
    if (!weapon)
    {
        Scr_AddEntity(nullptr);
        return;
    }
    const scrString_t tag = Scr_GetNumParam() > 1 ? Scr_GetConstLowercaseString(1) : SL_FindString("tag_weapon_right");
    Scr_AddEntity(Drop_Weapon(ent, weapon, tag));
}

// jb_mp_s: 0x10160740
static void PlayerCmd_SetWeaponAmmoClip(scr_entref_t entref)
{
    playerState_t &ps = PlayerState(entref);
    const int32_t weapon = G_GetWeaponIndexForName(StringParam(0));
    const int32_t ammo = Scr_GetInt(1);
    if (!weapon)
    {
        Scr_AddInt(0);
        return;
    }
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    if (weapDef->iClipIndex)
        ps.ammoclip[weapDef->iClipIndex] = ammo < 0 ? 0 : std::min(ammo, weapDef->iClipSize);
}

// jb_mp_s: 0x10160630
static void PlayerCmd_SetWeaponAmmoStock(scr_entref_t entref)
{
    playerState_t &ps = PlayerState(entref);
    const int32_t weapon = G_GetWeaponIndexForName(StringParam(0));
    const int32_t ammo = Scr_GetInt(1);
    if (!weapon)
        return;
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    if (weapDef->bClipOnly)
    {
        if (weapDef->iClipIndex)
            ps.ammoclip[weapDef->iClipIndex] = std::max(std::min(ammo, weapDef->iClipSize), 0);
    }
    else if (weapDef->iAmmoIndex)
    {
        ps.ammo[weapDef->iAmmoIndex] = std::max(std::min(ammo, BG_GetMaxAmmoForWeaponDef(&ps, weapDef)), 0);
    }
}

// jb_mp_s: 0x10160570
static void PlayerCmd_GetWeaponAmmoClip(scr_entref_t entref)
{
    const playerState_t &ps = PlayerState(entref);
    const int32_t weapon = G_GetWeaponIndexForName(StringParam(0));
    Scr_AddInt(weapon ? ps.ammoclip[gi.getWeaponDef(weapon)->iClipIndex] : 0);
}

// jb_mp_s: 0x10160490
static void PlayerCmd_GetWeaponAmmoStock(scr_entref_t entref)
{
    const playerState_t &ps = PlayerState(entref);
    const int32_t weapon = G_GetWeaponIndexForName(StringParam(0));
    Scr_AddInt(weapon ? StockOf(ps, gi.getWeaponDef(weapon)) : 0);
}

// jb_mp_s: 0x10160380
static void PlayerCmd_AnyAmmoForWeaponModes(scr_entref_t entref)
{
    const playerState_t &ps = PlayerState(entref);
    const char *const name = StringParam(0);
    const int32_t weapon = G_GetWeaponIndexForName(name);
    if (!weapon)
        Scr_VerifyWeaponIndex(weapon, name);
    int32_t ammo = BG_WeaponAmmo(&ps, weapon);
    if (const int32_t alt = (int32_t)gi.getWeaponDef(weapon)->altWeaponIndex)
        ammo += BG_WeaponAmmo(&ps, alt);
    Scr_AddInt(ammo ? 1 : 0);
}

static void AddWeaponsList(const playerState_t &ps, bool primariesOnly)
{
    Scr_MakeArray();
    for (int32_t i = 1; i < gi.getNumWeapons(); ++i)
    {
        const WeaponDef *const weapDef = gi.getWeaponDef(i);
        if (!HasWeapon(ps, i) || (primariesOnly && weapDef->inventoryType != WEAPINVENTORY_PRIMARY))
            continue;
        Scr_AddString(weapDef->szInternalName);
        Scr_AddArray();
    }
}

// jb_mp_s: 0x1015E370
static void PlayerCmd_GetWeaponsList(scr_entref_t entref)
{
    AddWeaponsList(PlayerState(entref), false);
}

// jb_mp_s: 0x1015E2C0
static void PlayerCmd_GetWeaponsListPrimaries(scr_entref_t entref)
{
    AddWeaponsList(PlayerState(entref), true);
}

// jb_mp_s: 0x1015D710
static void PlayerCmd_DisableWeapons(scr_entref_t entref)
{
    PlayerState(entref).weapFlags |= PWF_DISABLE_WEAPONS;
}

// jb_mp_s: 0x1015D6A0
static void PlayerCmd_EnableWeapons(scr_entref_t entref)
{
    PlayerState(entref).weapFlags &= ~(uint32_t)PWF_DISABLE_WEAPONS;
}

// jb_mp_s: 0x1015D5C0
static void PlayerCmd_SetSpreadOverride(scr_entref_t entref)
{
    playerState_t &ps = PlayerState(entref);
    if (Scr_GetNumParam() != 1)
        Scr_Error("USAGE: <player> setspreadoverride( <spread> )\n");
    const int32_t spread = Scr_GetInt(0);
    if (spread <= 0)
        Scr_ParamError(0, "setspreadoverride: spread must be > 0");
    if (spread >= 64)
        Scr_ParamError(0, va("setspreadoverride: spread must be < %d", 64));
    ps.spreadOverride = spread;
    ps.spreadOverrideState = SPREAD_OVERRIDE_ENABLED;
}

// jb_mp_s: 0x1015D510
static void PlayerCmd_ResetSpreadOverride(scr_entref_t entref)
{
    playerState_t &ps = PlayerState(entref);
    ps.spreadOverrideState = SPREAD_OVERRIDE_RESETTING;
    ps.aimSpreadScale = 255.0f;
}

// jb_mp_s: 0x1015ECC0
static void PlayerCmd_SetActionSlot(scr_entref_t entref)
{
    enum actionSlotType_t : int32_t
    {
        ACTIONSLOTTYPE_DONOTHING = 0,
        ACTIONSLOTTYPE_SPECIFYWEAPON = 1,
        ACTIONSLOTTYPE_ALTWEAPONTOGGLE = 2,
        ACTIONSLOTTYPE_NIGHTVISION = 3,
        ACTIONSLOTTYPE_PHONE = 4,        // my names
        ACTIONSLOTTYPE_GRENADECYCLE = 5,
    };
    playerState_t &ps = PlayerState(entref);
    const int32_t slot = Scr_GetInt(0) - 1;
    const int32_t slotCount = (int32_t)std::size(ps.actionSlotType);
    if (slot < 0 || slot >= slotCount)
        Scr_ParamError(0, va("Invalid slot (%i) given, expecting 1 - %i\n", slot + 1, slotCount));
    const char *const option = StringParam(1);
    if (_stricmp(option, "weapon") == 0)
    {
        const char *const name = StringParam(2);
        const int32_t weapon = gi.getWeaponIndexForName(name, false);
        if (!weapon)
            Scr_ParamError(2, va("Unknown weapon name \"%s\".\n", name));
        ps.actionSlotType[slot] = ACTIONSLOTTYPE_SPECIFYWEAPON;
        ps.actionSlotParam[slot] = weapon;
    }
    else if (_stricmp(option, "phone") == 0)
    {
        const char *const mode = Scr_GetString(2);
        ps.actionSlotType[slot] = ACTIONSLOTTYPE_PHONE;
        ps.actionSlotParam[slot] = _stricmp(mode, "toggle") == 0 ? 1 : _stricmp(mode, "cycle") == 0 ? 2 : 0;
    }
    else if (_stricmp(option, "altmode") == 0)
        ps.actionSlotType[slot] = ACTIONSLOTTYPE_ALTWEAPONTOGGLE;
    else if (_stricmp(option, "nightvision") == 0)
        ps.actionSlotType[slot] = ACTIONSLOTTYPE_NIGHTVISION;
    else if (_stricmp(option, "grenadecycle") == 0)
        ps.actionSlotType[slot] = ACTIONSLOTTYPE_GRENADECYCLE;
    else if (!*option)
        ps.actionSlotType[slot] = ACTIONSLOTTYPE_DONOTHING;
    else
        Scr_ParamError(1, "Invalid option: expected \"weapon\", \"altweapon\", or \"nightvision\".\n");
}

// ---- place and buttons ----

// jb_mp_s: 0x1015E000
static void PlayerCmd_setOrigin(scr_entref_t entref)
{
    gentity_t *const ent = GetPlayerEntity(entref);
    float origin[3];
    Scr_GetVector(0, origin);
    playerState_t &ps = ent->client->ps;
    SV_UnlinkEntity(ent);
    Vec3Copy(origin, ps.origin);
    ps.origin[2] += 1.0f;
    ps.eFlags ^= EF_TELEPORT_BIT;
    gi.playerStateToEntityState(&ps, &ent->s, true, true);
    Vec3Copy(ps.origin, ent->r.currentOrigin);
    SV_LinkEntity(ent);
}

// jb_mp_s: 0x1015E7B0
static void PlayerCmd_GetVelocity(scr_entref_t entref)
{
    Scr_AddVector(PlayerState(entref).velocity);
}

// jb_mp_s: 0x1015DF80
static void PlayerCmd_setAngles(scr_entref_t entref)
{
    gentity_t *const ent = GetPlayerEntity(entref);
    float angles[3];
    Scr_GetVector(0, angles);
    SetClientViewAngle(ent, angles);
    if (!ent->tagInfo)
        ent->r.currentAngles[0] = 0.0f;
}

// jb_mp_s: 0x1015E740
static void PlayerCmd_getAngles(scr_entref_t entref)
{
    Scr_AddVector(PlayerState(entref).viewangles);
}

template <uint32_t Buttons>
static void PlayerCmd_buttonPressed(scr_entref_t entref)
{
    const gclient_t &client = *GetPlayerEntity(entref)->client;
    Scr_AddInt((client.buttons | client.buttonsSinceLastFrame) & Buttons ? 1 : 0);
}

// jb_mp_s: 0x1015D060
static void PlayerCmd_buttonPressedDEVONLY(scr_entref_t)
{
    Scr_AddInt(0);
}

// jb_mp_s: 0x1015DBB0
static void PlayerCmd_playerADS(scr_entref_t entref)
{
    Scr_AddFloat(PlayerState(entref).fWeaponPosFrac);
}

// jb_mp_s: 0x1015DB30
static void PlayerCmd_isOnGround(scr_entref_t entref)
{
    Scr_AddInt(PlayerState(entref).groundEntityNum != ENTITYNUM_NONE ? 1 : 0);
}

// jb_mp_s: 0x1015DAB0
static void PlayerCmd_isInCover(scr_entref_t entref)
{
    Scr_AddInt((int32_t)(PlayerState(entref).coverState.flags & COVER_IN_COVER));
}

// jb_mp_s: 0x1015DA30
static void PlayerCmd_pingPlayer(scr_entref_t entref)
{
    gclient_t &client = *GetPlayerEntity(entref)->client;
    client.ps.eFlags |= 0x400000;
    client.compassPingTime = level.time + 3000;
}

// jb_mp_s: 0x1015E1C0
static void ScrCmd_IsLookingAt(scr_entref_t entref)
{
    const gentity_t *const ent = GetPlayerEntity(entref);
    Scr_AddInt(ent->client->lookAtEntity == Scr_GetEntity(0) ? 1 : 0);
}

// jb_mp_s: 0x1015D780
static void PlayerCmd_FreezeControls(scr_entref_t entref)
{
    GetPlayerEntity(entref)->client->bFrozen = Scr_GetInt(0);
}

// jb_mp_s: 0x1015D7E0
static void PlayerCmd_IsTalking(scr_entref_t entref)
{
    const int32_t elapsed = level.time - GetPlayerEntity(entref)->client->lastVoiceTime;
    Scr_AddInt(elapsed >= 0 && elapsed < atoi(gi.dvarString("g_voiceChatTalkingDuration")) ? 1 : 0);
}

// jb_mp_s: 0x1015F900
static void PlayerCmd_AllowADS(scr_entref_t entref)
{
    playerState_t &ps = PlayerState(entref);
    if (Scr_GetNumParam() != 1)
        Scr_Error("USAGE: <player> allowads( <boolean> )\n");
    if (Scr_GetInt(0))
    {
        ps.weapFlags &= ~PWF_DISABLE_ADS;
        return;
    }
    ps.weapFlags |= PWF_DISABLE_ADS;
    gi.exitAimDownSight(&ps);
}

// beginLocationSelection( material[, radius] ). jb_mp_s: 0x1015F9C0
static void PlayerCmd_BeginLocationSelection(scr_entref_t entref)
{
    playerState_t &ps = PlayerState(entref);
    const int32_t selector = GScr_GetLocSelIndex(StringParam(0));
    float fraction = 0.15f;
    if (Scr_GetNumParam() > 1)
    {
        const float radius = Scr_GetFloat(1);
        if (radius <= 0.0f)
            Scr_ParamError(1, "Radius of location selector must be greater than zero\n");
        const float height = level.compassMapWorldSize[1];
        fraction = std::clamp(height > 0.0f ? radius / height : radius / 1000.0f, 0.0f, 1.0f);
    }
    ps.locationSelectionInfo = selector | 4 * SnapFloatToInt(fraction * 63.0f);
}

// jb_mp_s: 0x1015D110
static void PlayerCmd_EndLocationSelection(scr_entref_t entref)
{
    PlayerState(entref).locationSelectionInfo = 0;
}

// ---- model and type ----

// jb_mp_s: 0x10160180
static void PlayerCmd_SetViewmodel(scr_entref_t entref)
{
    gclient_t &client = *GetPlayerEntity(entref)->client;
    const char *const name = StringParam(0);
    if (!name || !*name)
        Scr_ParamError(0, "usage: setviewmodel(<model name>)");
    client.sess.viewmodelIndex = G_ModelIndex(name);
}

// jb_mp_s: 0x1015D9C0
static void PlayerCmd_GetViewmodel(scr_entref_t entref)
{
    Scr_AddString(G_ModelName(GetPlayerEntity(entref)->client->sess.viewmodelIndex));
}

// jb_mp_s: 0x1015D250
static void PlayerCmd_SetPlayerType(scr_entref_t entref)
{
    gclient_t &client = *GetPlayerEntity(entref)->client;
    const int32_t type = Scr_GetInt(0);
    if (type <= 0 || type >= 11)
        Scr_Error("ERROR: player type is out of range\n");
    client.ps.curPlayerType = type;
    client.playerType = type;
    SendReliable(entref, va("%c %i", 'N', type));
}

// jb_mp_s: 0x1015D360
static void PlayerCmd_GetPlayerType(scr_entref_t entref)
{
    Scr_AddInt(PlayerState(entref).curPlayerType);
}

static void ClearScriptedAnim(playerState_t &ps)
{
    ps.scriptedAnim = 0;
    ps.legsTimer = 0;
    ps.legsAnim = 0;
    ps.torsoTimer = 0;
    ps.torsoAnim = 0;
    ps.eFlags &= ~(uint32_t)EF_SCRIPTED_ANIM;
}

// jb_mp_s: 0x1015EF90, 0x10213BE0
static void PlayerCmd_SetAnimScriptEvent(scr_entref_t entref)
{
    playerState_t &ps = PlayerState(entref);
    const char *const name = StringParam(0);
    const int32_t hash = name && *name ? G_HashName(name) : 0;
    if (!hash)
    {
        ClearScriptedAnim(ps);
        return;
    }
    ps.scriptedAnim = hash;
    ps.eFlags |= EF_SCRIPTED_ANIM;
}

// jb_mp_s: 0x1015D190
static void PlayerCmd_ClearAnimScriptEvent(scr_entref_t entref)
{
    ClearScriptedAnim(PlayerState(entref));
}

// ---- messages, menus and sounds ----

// jb_mp_s: 0x1015FBC0, 0x1015FB10
template <sayMode_t Mode>
static void PlayerCmd_Say(scr_entref_t entref)
{
    gentity_t *const ent = GetPlayerEntity(entref);
    char text[1024];
    Scr_ConstructMessageString(0, (int32_t)Scr_GetNumParam() - 1, "Client Chat Message", text, sizeof(text));
    G_Say(ent, nullptr, Mode, text);
}

// jb_mp_s: 0x1015E260
static void PlayerCmd_showScoreboard(scr_entref_t entref)
{
    SendScoreboard(GetPlayerEntity(entref));
}

template <bool NoMouse>
static void PlayerCmd_OpenMenu(scr_entref_t entref)
{
    if (GetPlayerEntity(entref)->client->sess.connected != CON_CONNECTED)
    {
        Scr_AddInt(0);
        return;
    }
    const int32_t index = GScr_GetScriptMenuIndex(StringParam(0));
    SendReliable(entref, va(NoMouse ? "%c %i 1" : "%c %i", 't', index));
    Scr_AddInt(1);
}

// jb_mp_s: 0x1015D960
static void PlayerCmd_CloseMenu(scr_entref_t entref)
{
    GetPlayerEntity(entref);
    SendReliable(entref, va("%c", 'u'));
}

// jb_mp_s: 0x1015D900
static void PlayerCmd_CloseInGameMenu(scr_entref_t entref)
{
    GetPlayerEntity(entref);
    SendReliable(entref, va("%c", 'K'));
}

// jb_mp_s: 0x1015D030
static void PlayerCmd_SpinIn(scr_entref_t entref)
{
    SendReliable(entref, va("%c %i", 'l', Scr_GetInt(0)));
}

// jb_mp_s: 0x1015CF70
static void PlayerCmd_SetCamera(scr_entref_t entref)
{
    const uint32_t count = Scr_GetNumParam();
    if (count > 2)
        Scr_Error("SetCamera takes 2 parameters: setcamera(<entity>, <cellphone>)\n");
    int32_t entnum = 0;
    int32_t phoneView = 0;
    if (count)
    {
        entnum = Scr_GetEntityRef(0).entnum;
        if (count > 1)
            phoneView = Scr_GetInt(1);
        const uint8_t svFlags = g_entities[entnum].r.svFlags;
        if (!(svFlags & SVF_BROADCAST) || (svFlags & SVF_NOCLIENT))
            Scr_Error("Entity is not set to broadcast; use setbroadcast()\n");
    }
    SendReliable(entref, va("%c %i %i", 'R', entnum, phoneView));
}

static int32_t GetReverbPriority()
{
    const char *const name = StringParam(0);
    if (strcmp(name, "snd_enveffectsprio_level") == 0)
        return 1;
    if (strcmp(name, "snd_enveffectsprio_shellshock") == 0)
        return 2;
    Scr_Error("priority must be 'snd_enveffectsprio_level' or 'snd_enveffectsprio_shellshock'\n");
}

static int32_t GetBusVolumePriority()
{
    static const char *const names[] = { "snd_busvolprio_level", "snd_busvolprio_stealth", "snd_busvolprio_sceneanim",
        "snd_busvolprio_holdbreath", "snd_busvolprio_pain", "snd_busvolprio_shellshock" };
    const char *const name = StringParam(0);
    for (int32_t i = 0; i < (int32_t)std::size(names); ++i)
    {
        if (strcmp(name, names[i]) == 0)
            return i + 1;
    }
    Scr_Error("priority must be 'snd_busvolprio_level', 'snd_busvolprio_stealth', 'snd_busvolprio_sceneanim', "
              "'snd_busvolprio_holdbreath', 'snd_busvolprio_pain', or 'snd_busvolprio_shellshock'\n");
}

// jb_mp_s: 0x1015F050
static void PlayerCmd_SetReverb(scr_entref_t entref)
{
    GetPlayerEntity(entref);
    const uint32_t count = Scr_GetNumParam();
    if (count < 2 || count > 5)
        Scr_Error("USAGE: player setReverb(\"priority\", \"roomtype\", drylevel = 1.0, wetlevel = 0.5, fadetime = 0);\n");
    const float dryLevel = count > 2 ? Scr_GetFloat(2) : 1.0f;
    const float wetLevel = count > 3 ? Scr_GetFloat(3) : 0.5f;
    const float fadeTime = count > 4 ? Scr_GetFloat(4) : 0.0f;
    const char *const roomType = StringParam(1);
    const int32_t priority = GetReverbPriority();
    SendReliable(entref, va("%c %i \"%s\" %g %g %g", 'r', priority, roomType, dryLevel, wetLevel, fadeTime));
}

// The DLL prints the time with %s. For 0 the game always sends "(null)". jb_mp_s: 0x1015E630, 0x1015E4E0
static void SendDeactivate(scr_entref_t entref, char command, int32_t priority)
{
    // SUQOS: DEVIATION - with other times the DLL reads text from a wrong place and may crash.
    SendReliable(entref, va("%c %i \"%s\"", command, priority, "(null)"));
}

static void PlayerCmd_DeactivateReverb(scr_entref_t entref)
{
    GetPlayerEntity(entref);
    if (Scr_GetNumParam() < 1 || Scr_GetNumParam() > 2)
        Scr_Error("USAGE: player deactivateReverb(\"priority\", fadetime = 0);\n");
    SendDeactivate(entref, 'D', GetReverbPriority());
}

static void PlayerCmd_DeactivateBusVolumes(scr_entref_t entref)
{
    GetPlayerEntity(entref);
    if (Scr_GetNumParam() < 1 || Scr_GetNumParam() > 2)
        Scr_Error("USAGE: player deactivatebusvolumes(\"priority\", fadetime = 0);\n");
    SendDeactivate(entref, 'F', GetBusVolumePriority());
}

// jb_mp_s: 0x1015FC70
static void PlayerCmd_SetBusVolumes(scr_entref_t entref)
{
    GetPlayerEntity(entref);
    const uint32_t count = Scr_GetNumParam();
    if (count < 2 || count > 3)
        Scr_Error("USAGE: player setbusvolumes(\"priority\", \"shock name\", fadetime = 0);\n");
    const float fadeTime = count > 2 ? Scr_GetFloat(2) : 0.0f;
    const char *const shock = StringParam(1);
    int32_t shockIndex = 0;
    for (int32_t i = 1; i < CS_SHELLSHOCKS_COUNT && *shock && !shockIndex; ++i)
    {
        const char *const name = gi.getConfigstring(CS_SHELLSHOCKS + i);
        if (!*name)
            break;
        if (_stricmp(name, shock) == 0)
            shockIndex = i;
    }
    SendReliable(entref, va("%c %i %i %g", 'E', GetBusVolumePriority(), shockIndex, fadeTime));
}

// jb_mp_s: 0x10160320, 0x101602C0
template <char Command>
static void iclientprint(scr_entref_t entref)
{
    GetPlayerEntity(entref);
    char text[1024];
    Scr_ConstructMessageString(0, (int32_t)Scr_GetNumParam() - 1, "Game Message", text, sizeof(text));
    gi.sendServerCommand(entref.entnum, G_CMD_CAN_IGNORE, va("%c \"%s\"", Command, text));
}

// jb_mp_s: 0x10160240
static void ScrCmd_PlayLocalSound(scr_entref_t entref)
{
    GetPlayerEntity(entref);
    const int32_t sound = G_SoundAliasIndex(StringParam(0));
    gi.sendServerCommand(entref.entnum, G_CMD_CAN_IGNORE, va("%c %i", 's', sound));
}

static bool IsValidDvarName(const char *name)
{
    if (!*name)
        return false;
    for (; *name; ++name)
    {
        if (!isalnum((unsigned char)*name) && *name != '_')
            return false;
    }
    return true;
}

// jb_mp_s: 0x1015FE20
static void PlayerCmd_SetClientDvar(scr_entref_t entref)
{
    GetPlayerEntity(entref);
    const char *const name = StringParam(0);
    char message[1024];
    const char *text;
    if (Scr_GetType(1) == SCR_VAR_ISTRING)
    {
        Scr_ConstructMessageString(1, (int32_t)Scr_GetNumParam() - 1, "Client Dvar Value", message, sizeof(message));
        text = message;
    }
    else
    {
        text = Scr_GetString(1);
    }
    if (!IsValidDvarName(name))
        Scr_Error(va("Dvar %s has an invalid dvar name", name));
    char value[1024];
    SendReliable(entref, va("%c %s \"%s\"", 'v', name, CleanDvarValue(text, value, sizeof(value))));
}

// jb_mp_s: 0x1015F1F0
static void PlayerCmd_SetClientDvars(scr_entref_t entref)
{
    GetPlayerEntity(entref);
    const uint32_t count = Scr_GetNumParam();
    if (count & 1)
        Scr_Error("Not enough parameters to setclientdvar() - must be an even number of parameters (dvar, value, dvar, "
                  "value, etc.)\n");
    char command[1024] = "v";
    size_t length = 1;
    for (uint32_t i = 0; i < count; i += 2)
    {
        const char *const name = StringParam(i);
        if (!IsValidDvarName(name))
            Scr_Error(va("Dvar %s has an invalid dvar name", name));
        char value[1024];
        const int32_t size = snprintf(command + length, sizeof(command) - length, " %s \"%s\"", name,
            CleanDvarValue(Scr_GetString(i + 1), value, sizeof(value)));
        length = std::min(length + (size_t)size, sizeof(command) - 1);
    }
    SendReliable(entref, command);
}

// jb_mp_s: 0x1015E920
static void PlayerCmd_GiveAchievement(scr_entref_t entref)
{
    GetPlayerEntity(entref);
    const char *const name = StringParam(0);
    if (!atoi(gi.dvarString("systemlink")) && !atoi(gi.dvarString("xblive_privatematch")))
        SendReliable(entref, va("%c %s", 'V', name));
}

// ---- perks ----

static constexpr int32_t PERK_COUNT = 29;

// PERK_COUNT for an unknown name. jb_mp_s: 0x1044D3F0
static int32_t GetPerkIndex(const char *name)
{
    // jb_mp_s: 0x10556598
    static const char *const names[PERK_COUNT] = { "flak_vest", "stability", "self_preservation", "proxy_mines", "gloves",
        "extra_frags", "extra_ammo", "explosive_awareness", "extra_damage", "extra_health", "extra_special",
        "massive_arsenal", "explosives_expert", "off_the_cuff", "blind_fold", "kung_fu", "limber_body", "steel_will",
        "silent_footsteps", "revive", "self_revive", "faster_reload", "trigger_happy", "deep_penetration",
        "exposeenemy", "endurance", "retaliation", "flack_jacket", "diffuse_kit" };
    constexpr size_t PREFIX_LENGTH = sizeof("specialty_") - 1;
    if (_strnicmp(name, "specialty_", PREFIX_LENGTH) != 0)
        return PERK_COUNT;
    int32_t i = 0;
    while (i < PERK_COUNT && _stricmp(name + PREFIX_LENGTH, names[i]) != 0)
        ++i;
    return i;
}

// jb_mp_s: 0x1015EC20. An unknown name sets bit 29, as in the DLL.
void G_SetPerk(int32_t clientNum, const char *name)
{
    gclient_t &client = g_clients[clientNum];
    const uint32_t bit = 1u << GetPerkIndex(name);
    client.ps.perks |= bit;
    client.sess.cs.perks |= bit;
}

static void PlayerCmd_SetPerk(scr_entref_t entref)
{
    GetPlayerEntity(entref);
    G_SetPerk(entref.entnum, StringParam(0));
}

static uint32_t GetPerkBit()
{
    const char *const name = StringParam(0);
    const int32_t perk = GetPerkIndex(name);
    if (perk == PERK_COUNT)
        Scr_Error(va("Unknown perk: %s\n", name));
    return 1u << perk;
}

// jb_mp_s: 0x1015EB10
static void PlayerCmd_HasPerk(scr_entref_t entref)
{
    const playerState_t &ps = PlayerState(entref);
    Scr_AddInt(ps.perks & GetPerkBit() ? 1 : 0);
}

// jb_mp_s: 0x1015EA30
static void PlayerCmd_UnsetPerk(scr_entref_t entref)
{
    gclient_t &client = *GetPlayerEntity(entref)->client;
    const uint32_t bit = GetPerkBit();
    client.ps.perks &= ~bit;
    client.sess.cs.perks &= ~bit;
}

// jb_mp_s: 0x1015D0A0
static void PlayerCmd_ClearPerks(scr_entref_t entref)
{
    gclient_t &client = *GetPlayerEntity(entref)->client;
    client.ps.perks = 0;
    client.sess.cs.perks = 0;
}

// ---- session ----

// jb_mp_s: 0x10161CE0
static void PlayerCmd_spawn(scr_entref_t entref)
{
    gentity_t *const ent = GetPlayerEntity(entref);
    float origin[3];
    float angles[3];
    Scr_GetVector(0, origin);
    Scr_GetVector(1, angles);
    ClientSpawn(ent, origin, angles);
}

// jb_mp_s: 0x1015D8A0
static void PlayerCmd_setEnterTime(scr_entref_t entref)
{
    GetPlayerEntity(entref)->client->sess.enterTime = Scr_GetInt(0);
}

// jb_mp_s: 0x1015E410
static void PlayerCmd_AllowSpectateTeam(scr_entref_t entref)
{
    clientSession_t &sess = GetPlayerEntity(entref)->client->sess;
    const char *const team = StringParam(0);
    int32_t bit;
    if (strcmp(team, "allies") == 0)
        bit = 1 << TEAM_ALLIES;
    else if (strcmp(team, "axis") == 0)
        bit = 1 << TEAM_AXIS;
    else if (strcmp(team, "none") == 0)
        bit = 1 << TEAM_FREE;
    else if (strcmp(team, "freelook") == 0)
        bit = 1 << 4;
    else
        Scr_ParamError(0, "team must be \"axis\", \"allies\", \"none\", or \"freelook\"");
    if (Scr_GetInt(1))
        sess.noSpectate &= ~bit;
    else
        sess.noSpectate |= bit;
}

// jb_mp_s: 0x1015D430
static void PlayerCmd_GetGuid(scr_entref_t entref)
{
    GetPlayerEntity(entref);
    Scr_AddInt(gi.getGuid(entref.entnum));
}

// jb_mp_s: 0x10161690
static void PlayerCmd_Suicide(scr_entref_t entref)
{
    gentity_t *const ent = GetPlayerEntity(entref);
    ent->flags &= ~(uint32_t)(FL_GODMODE | FL_DEMI_GODMODE);
    ent->health = 0;
    ent->client->ps.stats[STAT_HEALTH] = 0;
    player_die(ent, ent, ent, 100000, nullptr, MOD_SUICIDE, 0, nullptr, HITLOC_NONE, 0);
}

// ---- damage ----

static void ApplyKnockback(gentity_t *ent, const float *dir, int32_t damage, int32_t dflags)
{
    playerState_t &ps = ent->client->ps;
    float scale = 0.3f;
    if (ps.pm_flags & PMF_PRONE)
        scale = 0.02f;
    else if (ps.pm_flags & PMF_DUCKED)
        scale = 0.15f;
    const int32_t knockback = std::min((int32_t)((double)damage * scale), 60);
    if ((ent->flags & FL_NO_KNOCKBACK) || (dflags & DFLAG_NO_KNOCKBACK) || !knockback || (ps.eFlags & EF_TURRET_ACTIVE))
        return;
    Vec3Mad(ps.velocity, (double)(g_knockback.current.value * (float)knockback / 250.0f), dir, ps.velocity);
    if (!ps.pm_time)
    {
        ps.pm_time = std::clamp(2 * knockback, 50, 200);
        ps.pm_flags |= PMF_TIME_KNOCKBACK;
    }
}

// The way he is pushed, for his animation.
static int32_t FlinchAnim(const playerState_t &ps, const float *dir)
{
    if (!dir)
        return ANIM_MT_FLINCH_FORWARD;
    float yaw = ps.viewangles[1];
    if (yaw < 0.0f)
        yaw += 360.0f;
    float difference = vectoyaw(dir) - (float)(int32_t)yaw;
    if (difference < 0.0f)
        difference += 360.0f;
    if (difference >= 315.0f || difference < 45.0f)
        return ANIM_MT_FLINCH_FORWARD;
    if (difference >= 135.0f && difference < 225.0f)
        return ANIM_MT_FLINCH_BACKWARD;
    return difference < 135.0f ? ANIM_MT_FLINCH_LEFT : ANIM_MT_FLINCH_RIGHT;
}

// The script hurts a player. jb_mp_s: 0x10160830
static void PlayerCmd_finishPlayerDamage(scr_entref_t entref)
{
    gentity_t *const ent = GetPlayerEntity(entref);
    gclient_t *const client = ent->client;
    playerState_t &ps = client->ps;
    const auto entityParam = [](uint32_t index) {
        return Scr_GetType(index) == SCR_VAR_POINTER && Scr_GetPointerType(index) == SCR_VAR_ENTITY ? Scr_GetEntity(index)
                                                                                                   : G_WorldEntity();
    };
    gentity_t *const inflictor = entityParam(0);
    gentity_t *const attacker = entityParam(1);
    int32_t damage = Scr_GetInt(2);
    if (damage <= 0)
        return;
    const int32_t dflags = Scr_GetInt(3);
    const int32_t mod = G_MeansOfDeathFromScriptParam(4);
    const int32_t weapon = G_GetWeaponIndexForName(StringParam(5));
    float point[3]{};
    float direction[3]{};
    const bool hasPoint = Scr_GetType(6) != SCR_VAR_UNDEFINED;
    const bool hasDir = Scr_GetType(7) != SCR_VAR_UNDEFINED;
    if (hasPoint)
        Scr_GetVector(6, point);
    if (hasDir)
    {
        Scr_GetVector(7, direction);
        Vec3Normalize(direction);
    }
    const hitLocation_t hitLoc = G_GetHitLocationIndexFromString(StringParam(8));
    const int32_t timeOffset = Scr_GetInt(9);
    if (ps.pm_type == PM_DEAD)
        Scr_Error("Trying to do damage to a client that is already dead");

    ApplyKnockback(ent, direction, damage, dflags);
    if (ent->flags & FL_GODMODE)
        return;

    gentity_t *flesh = nullptr;
    if (weapon && gi.getWeaponDef(weapon)->weapType == WEAPTYPE_BULLET
        && (mod == MOD_PISTOL_BULLET || mod == MOD_RIFLE_BULLET || mod == MOD_HEAD_SHOT))
    {
        // For the others, and for himself.
        const int32_t word = ps.clientNum >> 5;
        const int32_t bit = 1 << (ps.clientNum & 31);
        flesh = G_TempEntity(point, EV_BULLET_HIT);
        flesh->s.weapon = weapon;
        flesh->s.eventParm = DirToByte(direction);
        flesh->s.surfType = SURF_TYPE_FLESH;
        flesh->s.un1.eventParm2 = hitLoc == HITLOC_HEAD ? 1 : 0;
        flesh->s.otherEntityNum = attacker->s.number;
        flesh->r.clientMask[word] |= bit;
        gentity_t *const own = G_TempEntity(point,
            gi.getWeaponDef(weapon)->bRifleBullet ? EV_BULLET_HIT_CLIENT_LARGE : EV_BULLET_HIT_CLIENT_SMALL);
        own->s.weapon = weapon;
        own->s.surfType = SURF_TYPE_FLESH;
        own->s.otherEntityNum = attacker->s.number;
        own->s.clientNum = ps.clientNum;
        own->r.clientMask[0] = -1;
        own->r.clientMask[1] = -1;
        own->r.clientMask[word] &= ~bit;
    }

    client->damage_blood += damage;
    Vec3Copy(hasDir ? direction : ent->r.currentOrigin, client->damage_from);
    client->damage_fromWorld = hasDir ? 0 : 1;
    if ((ent->flags & FL_DEMI_GODMODE) && ent->health - damage <= 0)
        damage = ent->health - 1;
    ps.damageTimer += (int32_t)(float)((double)player_dmgtimer_timePerPoint.current.value * damage);
    ps.flinchYawAnim = FlinchAnim(ps, hasDir ? direction : nullptr);
    if ((float)ps.damageTimer > player_dmgtimer_maxTime.current.value)
        ps.damageTimer = (int32_t)player_dmgtimer_maxTime.current.value;
    ps.damageDuration = ps.damageTimer;
    ent->health -= damage;
    Scr_AddEntity(attacker);
    Scr_AddInt(damage);
    Scr_Notify(ent, SL_FindString("damage"), 2);

    const entityHandler_t &handler = entityHandlers[ent->handler];
    if (!handler.die)
        G_PrintWarning("No die handler for player entity type %i", (int32_t)ent->handler);
    if (ent->health > 0 && (!client->unknown_34B4[0] || client->unknown_34B4[1] == level.time))
    {
        if (handler.pain)
            handler.pain(ent, attacker, damage, hasPoint ? point : nullptr, mod, direction, hitLoc, weapon);
        ps.stats[STAT_HEALTH] = ent->health;
        return;
    }
    if (flesh)
        flesh->s.un1.eventParm2 |= 2;
    // The DLL compares without the sign, so it is also -999 where nothing is left over.
    if ((uint32_t)ent->health <= (uint32_t)-1000)
        ent->health = -999;
    if (handler.die)
        handler.die(ent, inflictor, attacker, damage, hasPoint ? point : nullptr, mod, weapon, direction, hitLoc, timeOffset);
    if (ent->r.inuse)
        ps.stats[STAT_HEALTH] = ent->health;
}

// ---- the table ----

static const ScriptMethod s_playerMethods[] = {
// Made from docs/SCRIPT.md. jb_mp_s: 0x104B21B0
    { "giveweapon", PlayerCmd_giveWeapon, 0x10161E20, false },
    { "takeweapon", PlayerCmd_takeWeapon, 0x101615E0, false },
    { "returnweapon", PlayerCmd_returnWeapon, 0x10161A80, false },
    { "takeallweapons", PlayerCmd_takeAllWeapons, 0x101619A0, false },
    { "takeweaponsandphone", PlayerCmd_takeWeaponsAndPhone, 0x1015E130, false },
    { "getcurrentweapon", PlayerCmd_getCurrentWeapon, 0x1015E8A0, false },
    { "getcurrentoffhand", PlayerCmd_getCurrentOffhand, 0x1015E820, false },
    { "hasweapon", PlayerCmd_hasWeapon, 0x1015F470, false },
    { "switchtoweapon", PlayerCmd_switchToWeapon, 0x101614A0, false },
    { "switchtooffhand", PlayerCmd_switchToOffhand, 0x10161360, false },
    { "givestartammo", PlayerCmd_giveStartAmmo, 0x10161D60, false },
    { "givemaxammo", PlayerCmd_giveMaxAmmo, 0x10161B60, false },
    { "getfractionstartammo", PlayerCmd_getFractionStartAmmo, 0x10161200, false },
    { "getfractionmaxammo", PlayerCmd_getFractionMaxAmmo, 0x10161090, false },
    { "setorigin", PlayerCmd_setOrigin, 0x1015E000, false },
    { "getvelocity", PlayerCmd_GetVelocity, 0x1015E7B0, false },
    { "setplayerangles", PlayerCmd_setAngles, 0x1015DF80, false },
    { "getplayerangles", PlayerCmd_getAngles, 0x1015E740, false },
    { "usebuttonpressed", PlayerCmd_buttonPressed<BUTTON_USE | BUTTON_USE_RELOAD>, 0x1015DF00, false },
    { "jumpbuttonpressed", PlayerCmd_buttonPressed<BUTTON_JUMP>, 0x1015DE50, false },
    { "attackbuttonpressed", PlayerCmd_buttonPressed<BUTTON_ATTACK>, 0x1015DDD0, false },
    { "meleebuttonpressed", PlayerCmd_buttonPressed<BUTTON_MELEE>, 0x1015DD50, false },
    { "fragbuttonpressed", PlayerCmd_buttonPressed<BUTTON_FRAG>, 0x1015DCD0, false },
    { "secondaryoffhandbuttonpressed", PlayerCmd_buttonPressed<BUTTON_SMOKE>, 0x1015DC50, false },
    { "playerads", PlayerCmd_playerADS, 0x1015DBB0, false },
    { "isonground", PlayerCmd_isOnGround, 0x1015DB30, false },
    { "isincover", PlayerCmd_isInCover, 0x1015DAB0, false },
    { "pingplayer", PlayerCmd_pingPlayer, 0x1015DA30, false },
    { "setviewmodel", PlayerCmd_SetViewmodel, 0x10160180, false },
    { "getviewmodel", PlayerCmd_GetViewmodel, 0x1015D9C0, false },
    { "beginlocationselection", PlayerCmd_BeginLocationSelection, 0x1015F9C0, false },
    { "endlocationselection", PlayerCmd_EndLocationSelection, 0x1015D110, false },
    { "buttonpressed", PlayerCmd_buttonPressedDEVONLY, 0x1015D060, false },
    { "sayall", PlayerCmd_Say<SAY_ALL>, 0x1015FBC0, false },
    { "sayteam", PlayerCmd_Say<SAY_TEAM>, 0x1015FB10, false },
    { "showscoreboard", PlayerCmd_showScoreboard, 0x1015E260, false },
    { "setspawnweapon", PlayerCmd_setSpawnWeapon, 0x10161840, false },
    { "dropitem", PlayerCmd_dropItem, 0x10161720, false },
    { "finishplayerdamage", PlayerCmd_finishPlayerDamage, 0x10160830, false },
    { "suicide", PlayerCmd_Suicide, 0x10161690, false },
    { "openmenu", PlayerCmd_OpenMenu<false>, 0x101600C0, false },
    { "openmenunomouse", PlayerCmd_OpenMenu<true>, 0x10160000, false },
    { "closemenu", PlayerCmd_CloseMenu, 0x1015D960, false },
    { "closeingamemenu", PlayerCmd_CloseInGameMenu, 0x1015D900, false },
    { "spinin", PlayerCmd_SpinIn, 0x1015D030, false },
    { "setcamera", PlayerCmd_SetCamera, 0x1015CF70, false },
    { "freezecontrols", PlayerCmd_FreezeControls, 0x1015D780, false },
    { "disableweapons", PlayerCmd_DisableWeapons, 0x1015D710, false },
    { "enableweapons", PlayerCmd_EnableWeapons, 0x1015D6A0, false },
    { "setreverb", PlayerCmd_SetReverb, 0x1015F050, false },
    { "deactivatereverb", PlayerCmd_DeactivateReverb, 0x1015E630, false },
    { "setbusvolumes", PlayerCmd_SetBusVolumes, 0x1015FC70, false },
    { "deactivatebusvolumes", PlayerCmd_DeactivateBusVolumes, 0x1015E4E0, false },
    { "setweaponammoclip", PlayerCmd_SetWeaponAmmoClip, 0x10160740, false },
    { "setweaponammostock", PlayerCmd_SetWeaponAmmoStock, 0x10160630, false },
    { "getweaponammoclip", PlayerCmd_GetWeaponAmmoClip, 0x10160570, false },
    { "getweaponammostock", PlayerCmd_GetWeaponAmmoStock, 0x10160490, false },
    { "anyammoforweaponmodes", PlayerCmd_AnyAmmoForWeaponModes, 0x10160380, false },
    { "iprintln", iclientprint<'f'>, 0x10160320, false },
    { "iprintlnbold", iclientprint<'g'>, 0x101602C0, false },
    { "spawn", PlayerCmd_spawn, 0x10161CE0, false },
    { "setentertime", PlayerCmd_setEnterTime, 0x1015D8A0, false },
    { "cloneplayer", PlayerCmd_ClonePlayer, 0x1015F550, false },
    { "setclientdvar", PlayerCmd_SetClientDvar, 0x1015FE20, false },
    { "setclientdvars", PlayerCmd_SetClientDvars, 0x1015F1F0, false },
    { "islookingat", ScrCmd_IsLookingAt, 0x1015E1C0, false },
    { "playlocalsound", ScrCmd_PlayLocalSound, 0x10160240, false },
    { "istalking", PlayerCmd_IsTalking, 0x1015D7E0, false },
    { "allowspectateteam", PlayerCmd_AllowSpectateTeam, 0x1015E410, false },
    { "getguid", PlayerCmd_GetGuid, 0x1015D430, false },
    { "allowads", PlayerCmd_AllowADS, 0x1015F900, false },
    { "setspreadoverride", PlayerCmd_SetSpreadOverride, 0x1015D5C0, false },
    { "resetspreadoverride", PlayerCmd_ResetSpreadOverride, 0x1015D510, false },
    { "setactionslot", PlayerCmd_SetActionSlot, 0x1015ECC0, false },
    { "getweaponslist", PlayerCmd_GetWeaponsList, 0x1015E370, false },
    { "getweaponslistprimaries", PlayerCmd_GetWeaponsListPrimaries, 0x1015E2C0, false },
    { "setplayertype", PlayerCmd_SetPlayerType, 0x1015D250, false },
    { "getplayertype", PlayerCmd_GetPlayerType, 0x1015D360, false },
    { "setanimscriptevent", PlayerCmd_SetAnimScriptEvent, 0x1015EF90, false },
    { "clearanimscriptevent", PlayerCmd_ClearAnimScriptEvent, 0x1015D190, false },
    { "setperk", PlayerCmd_SetPerk, 0x1015EC20, false },
    { "hasperk", PlayerCmd_HasPerk, 0x1015EB10, false },
    { "clearperks", PlayerCmd_ClearPerks, 0x1015D0A0, false },
    { "unsetperk", PlayerCmd_UnsetPerk, 0x1015EA30, false },
    { "giveachievement", PlayerCmd_GiveAchievement, 0x1015E920, false },
};

const ScriptMethod *Player_GetMethod(const char *name)
{
    for (const ScriptMethod &method : s_playerMethods)
    {
        if (strcmp(method.name, name) == 0)
            return &method;
    }
    return nullptr;
}

// ---- vehicles ----

// Multiplayer can not make a vehicle (Vehicle_SpawnError), so each of the methods ends in the check that they all start
// with. jb_mp_s: 0x10183A80
static void Scr_NotAVehicle(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    if (ent->classname != SL_FindString("script_vehicle"))
        Scr_Error(va("entity %i is not a script_vehicle\n", entref.entnum));
    Scr_Error(va("entity %i doesn't have a script_vehicle\n", entref.entnum));
}

// jb_mp_s: 0x104B25E0
static const ScriptMethod s_vehicleMethods[] = {
    { "freehelicopter", Scr_NotAVehicle, 0x10170E90, false },
    { "setspeed", Scr_NotAVehicle, 0x101848D0, false },
    { "getspeed", Scr_NotAVehicle, 0x10184850, false },
    { "getspeedmph", Scr_NotAVehicle, 0x101847C0, false },
    { "resumespeed", Scr_NotAVehicle, 0x10184720, false },
    { "setyawspeed", Scr_NotAVehicle, 0x101845C0, false },
    { "setmaxpitchroll", Scr_NotAVehicle, 0x101844A0, false },
    { "setturningability", Scr_NotAVehicle, 0x10184410, false },
    { "setairresistance", Scr_NotAVehicle, 0x10184450, false },
    { "sethoverparams", Scr_NotAVehicle, 0x101843A0, false },
    { "setneargoalnotifydist", Scr_NotAVehicle, 0x10184360, false },
    { "setvehgoalpos", Scr_NotAVehicle, 0x10184270, false },
    { "setgoalyaw", Scr_NotAVehicle, 0x10184220, false },
    { "cleargoalyaw", Scr_NotAVehicle, 0x101841E0, false },
    { "settargetyaw", Scr_NotAVehicle, 0x10184190, false },
    { "cleartargetyaw", Scr_NotAVehicle, 0x10184150, false },
    { "setlookatent", Scr_NotAVehicle, 0x10183D90, false },
    { "clearlookatent", Scr_NotAVehicle, 0x10183D40, false },
    { "setvehweapon", Scr_NotAVehicle, 0x10184A40, false },
    { "fireweapon", Scr_NotAVehicle, 0x10186100, false },
    { "setturrettargetvec", Scr_NotAVehicle, 0x10184020, false },
    { "setturrettargetent", Scr_NotAVehicle, 0x10183F30, false },
    { "clearturrettarget", Scr_NotAVehicle, 0x10183EB0, false },
    { "setvehicleteam", Scr_NotAVehicle, 0x10184AB0, false },
    { "setdamagestage", Scr_NotAVehicle, 0x10170E40, false },
};

const ScriptMethod *Helicopter_GetMethod(const char *name)
{
    for (const ScriptMethod &method : s_vehicleMethods)
    {
        if (strcmp(method.name, name) == 0)
            return &method;
    }
    return nullptr;
}

} // namespace qos
