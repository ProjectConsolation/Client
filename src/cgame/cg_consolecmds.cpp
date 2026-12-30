// The console commands of the client game. cgame_mp/cg_consolecmds_mp.cpp of the original.

#include "bgame/bg_math.h"
#include "bgame/bg_playertypes.h"
#include "cg_dvars.h"
#include "cg_import.h"
#include "cg_local.h"
#include "cg_text.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

constexpr int32_t ACTION_DELAY_MSEC = 300;
constexpr int32_t ACTION_SLOTS = 5;
constexpr int32_t ANY_INVENTORY_TYPE = 6;

enum ActionSlotType : int32_t // my names, but for the first
{
    ACTIONSLOT_NONE = 0,
    ACTIONSLOT_WEAPON = 1,
    ACTIONSLOT_ALTWEAPON = 2,
    ACTIONSLOT_NIGHTVISION = 3,
    ACTIONSLOT_PHONE = 4,
    ACTIONSLOT_OFFHAND = 5,
};

static uint32_t PhoneWeapon()
{
    return (uint32_t)cgi.getWeaponIndexForName("phone_mp");
}

// A living player who can move. In 0x102996F0, 0x10298E80 and 0x1029A0D0
static bool CanUseActions()
{
    return cg.nextSnap && !(cg.predictedPlayerState.pm_flags & (PMF_RESPAWNED | PMF_FROZEN)) && cg.nextSnap->ps.otherFlags & 4
        && !(cg.snap->ps.pm_flags & PMF_UNKNOWN_40000);
}

static bool IsActionReady()
{
    return cg.time - cg.lastActionSlotTime >= ACTION_DELAY_MSEC;
}

static bool HoldsGadget()
{
    const weapClass_t weapClass = cgi.getWeaponDef((int32_t)cg.weaponLatestPrimaryIdx)->weapClass;
    return weapClass == WEAPCLASS_PHONE || weapClass == WEAPCLASS_TASER;
}

// ---- choosing a weapon ----

// jb_mp_s: 0x10294E30
static bool CG_WeaponSelectable()
{
    constexpr uint32_t PWF_NO_WEAPON_CHANGE = 0x80; // my name
    const playerState_t &ps = cg.predictedPlayerState;
    return !(ps.pm_flags & (PMF_RESPAWNED | PMF_FROZEN)) && !(ps.weapFlags & PWF_NO_WEAPON_CHANGE)
        && cg.time - cg.weaponSelectTime >= cgv.cg_weaponCycleDelay.integer && cg.nextSnap->ps.otherFlags & 4
        && ps.weaponstate != WEAPON_RAISING_SILENCER_ON && ps.weaponstate != WEAPON_RAISING_SILENCER_OFF;
}

// jb_mp_s: 0x10299420
void CG_NextWeapon_f()
{
    if (!cg.nextSnap || cg.predictedPlayerState.coverState.flags & COVER_MODE_DASH)
        return;
    if (cgi.isScoreboardMenuOpen())
    {
        CG_ScrollScoreboardUp();
        return;
    }
    if (!CG_WeaponSelectable())
        return;
    cg.weaponSelectTime = cg.time;
    if (HoldsGadget() && CG_PlayerHasWeapon((uint32_t)cg.weaponBeforePhone))
        CG_SelectWeaponIndex(0, (uint32_t)cg.weaponBeforePhone);
    else
        CG_CycleWeapPrimary(0, true, false, ANY_INVENTORY_TYPE);
}

// jb_mp_s: 0x102993D0
static void CG_PrevWeapon_f()
{
    if (!cg.nextSnap)
        return;
    if (cgi.isScoreboardMenuOpen())
    {
        CG_ScrollScoreboardDown();
        return;
    }
    if (!CG_WeaponSelectable())
        return;
    cg.weaponSelectTime = cg.time;
    CG_CycleWeapPrimary(0, false, false, ANY_INVENTORY_TYPE);
}

// jb_mp_s: 0x10299580 (primary), 0x102994C0 (sidearm)
static void SelectOfType(weapInventoryType_t type)
{
    if (!cg.nextSnap)
        return;
    if (cgi.isScoreboardMenuOpen())
    {
        CG_ScrollScoreboardUp();
        return;
    }
    if (!CG_WeaponSelectable())
        return;
    cg.weaponSelectTime = cg.time;
    if (HoldsGadget() && CG_PlayerHasWeapon((uint32_t)cg.weaponBeforePhone))
        CG_SelectWeaponIndex(0, (uint32_t)cg.weaponBeforePhone);
    else
        CG_CycleWeapPrimary(0, true, false, type);
}

// jb_mp_s: 0x10298E80
static void CG_ToggleSilencer_f()
{
    if (cgi.commandArgCount() != 1)
    {
        CG_Printf(0, "USAGE: togglesilencer\n");
        return;
    }
    const playerState_t &ps = cg.predictedPlayerState;
    if (!CanUseActions() || !IsActionReady() || ps.coverState.flags & COVER_MODE_DASH || ps.pm_flags & PMF_SPRINTING)
        return;
    const weaponstate_t state = ps.weaponstate;
    if ((state >= WEAPON_RAISING && state <= WEAPON_MELEE_END) || state == WEAPON_RAISING_SILENCER_ON
        || state == WEAPON_RAISING_SILENCER_OFF || !cg.weaponSelect)
    {
        return;
    }
    const uint32_t other = (uint32_t)cgi.getWeaponDef((int32_t)cg.weaponSelect)->silencerWeaponIndex;
    if (!other || !CG_PlayerHasWeapon(other))
        return;
    CG_SelectWeaponIndex(0, other);
    cg.lastActionSlotTime = cg.time;
}

// ---- action slots ----

// The weapon's other mode, or the first gun that has one, if possible with ammunition. jb_mp_s: 0x10296C10, 0x10295780
static uint32_t FindAltWeapon()
{
    const uint32_t selected = cg.weaponSelect;
    if (const uint32_t alt = (uint32_t)cgi.getWeaponDef((int32_t)selected)->altWeaponIndex)
        return alt;
    const uint32_t count = (uint32_t)CG_GetWeaponCount() - 1;
    const uint32_t start = selected ? selected : 1;
    for (const bool withAmmo : { true, false })
    {
        for (uint32_t i = start % count + 1; i != start; i = i % count + 1)
        {
            const WeaponDef *const weapDef = cgi.getWeaponDef((int32_t)i);
            if (weapDef->inventoryType == WEAPINVENTORY_PRIMARY && CG_PlayerHasWeapon(i)
                && (!withAmmo || CG_WeaponHasAmmo(weapDef)) && weapDef->altWeaponIndex)
            {
                return (uint32_t)weapDef->altWeaponIndex;
            }
        }
    }
    return 0;
}

// jb_mp_s: 0x10297480
static bool SelectAltWeapon()
{
    const weaponstate_t state = cg.predictedPlayerState.weaponstate;
    if ((state >= WEAPON_RAISING_ALTSWITCH && state <= WEAPON_DROPPING_QUICK) || state == WEAPON_RAISING_SILENCER_ON
        || state == WEAPON_RAISING_SILENCER_OFF)
    {
        return false;
    }
    const uint32_t alt = FindAltWeapon();
    if (alt)
        CG_SelectWeaponIndex(0, alt);
    return alt != 0;
}

// The map on the phone. jb_mp_s: 0x102996F0
static void CG_TogglePhone_f()
{
    if (!CanUseActions() || !IsActionReady())
        return;
    const uint32_t phone = PhoneWeapon();
    if ((uint32_t)cg.predictedPlayerState.weapon == phone)
    {
        const uint32_t before = (uint32_t)cg.weaponBeforePhone;
        CG_SelectWeaponIndex(0, CG_PlayerHasWeapon(before) ? before : 0);
        cgi.setDvar("hud_phoneMap", "0");
        cgi.setDvar("hud_phoneObjectives", "0");
    }
    else
    {
        CG_SelectWeaponIndex(0, phone);
        cgi.setDvar("hud_phoneMap", "1");
    }
    cg.lastActionSlotTime = cg.time;
}

// jb_mp_s: in 0x1029A0D0
static void UsePhoneSlot(int32_t mode)
{
    const uint32_t phone = PhoneWeapon();
    const bool isPhoneOut = cg.weaponLatestPrimaryIdx == phone;
    switch (mode)
    {
    case PHONE_MODE_CAMERA:
        CG_TogglePhone_f();
        break;
    case PHONE_MODE_BOOMMIC:
        break; // 0x10295060: nothing but the delay
    case PHONE_MODE_OBJECTIVES:
        if (isPhoneOut)
        {
            cg.phoneActionSlot = cg.phoneModeState;
        }
        else
        {
            CG_SelectWeaponIndex(0, phone);
            cg.phoneActionSlot = PHONE_MODE_OBJECTIVES;
        }
        break;
    default:
        if (!isPhoneOut)
        {
            cg.weaponBeforePhone = (int32_t)cg.weaponLatestPrimaryIdx;
            cg.phoneActionSlot = mode;
            CG_SelectWeaponIndex(0, phone);
        }
        else if (cg.phoneModeState != mode)
        {
            cg.phoneActionSlot = cg.phoneModeState;
        }
        else if (CG_PlayerHasWeapon((uint32_t)cg.weaponBeforePhone))
        {
            CG_SelectWeaponIndex(0, (uint32_t)cg.weaponBeforePhone);
        }
        else
        {
            CG_CycleWeapPrimary(0, true, false, ANY_INVENTORY_TYPE);
        }
        break;
    }
    cg.lastActionSlotTime = cg.time;
}

// The number of the slot, -1 for a wrong one. jb_mp_s: 0x10298FE0
static int32_t GetActionSlotArg()
{
    if (cgi.commandArgCount() < 2)
    {
        CG_Printf(0, "USAGE: +/-actionslot <number>\n");
        return -1;
    }
    const int32_t number = std::atoi(cgi.commandArg(1));
    if (number >= 1 && number <= ACTION_SLOTS)
        return number - 1;
    CG_Printf(0, "+/-actionslot; number given is out of range.  Was %i, expected 1 thru %i.\n", number, ACTION_SLOTS);
    return -1;
}

// jb_mp_s: 0x1029A0D0
static void CG_ActionSlotDown_f()
{
    if (!CanUseActions() || !IsActionReady())
        return;
    const int32_t slot = GetActionSlotArg();
    if (slot < 0)
        return;
    const playerState_t &ps = cg.predictedPlayerState;
    const int32_t param = ps.actionSlotParam[slot];
    bool isDone = false;
    switch (ps.actionSlotType[slot])
    {
    case ACTIONSLOT_WEAPON:
        if ((uint32_t)param == cg.weaponSelect)
        {
            // Back to the gun
            const uint32_t latest = cg.weaponLatestPrimaryIdx;
            if ((uint32_t)param == latest || !CG_PlayerHasWeapon(latest))
            {
                isDone = CG_CycleWeapPrimary(0, true, false, ANY_INVENTORY_TYPE);
            }
            else
            {
                CG_SelectWeaponIndex(0, latest);
                isDone = true;
            }
        }
        else if (CG_PlayerHasWeapon((uint32_t)param) && ps.weapon != param)
        {
            CG_SelectWeaponIndex(0, (uint32_t)param);
            isDone = true;
        }
        break;
    case ACTIONSLOT_ALTWEAPON:
        isDone = SelectAltWeapon();
        break;
    case ACTIONSLOT_NIGHTVISION:
        cg.extraButtons |= BUTTON_NIGHTVISION;
        isDone = true;
        break;
    case ACTIONSLOT_PHONE:
        UsePhoneSlot(param);
        break;
    case ACTIONSLOT_OFFHAND:
        isDone = CG_CycleWeapOffhand(0, false, false);
        break;
    default:
        break;
    }
    if (isDone)
        cg.lastActionSlotTime = cg.time;
}

// Only checks its argument. jb_mp_s: 0x102990A0
static void CG_ActionSlotUp_f()
{
    if (CanUseActions())
        GetActionSlotArg();
}

// ---- others ----

// jb_mp_s: 0x10289630
static void CG_Viewpos_f()
{
    if (!cg.nextSnap)
        return;
    const float *const origin = cg.refdef.vieworg;
    CG_Printf(0, "Camera Position: (%.0f %.0f %.0f) : %.0f %.0f\n", origin[0], origin[1], origin[2], cg.refdefViewAngles[1],
        cg.refdefViewAngles[0]);
}

// jb_mp_s: 0x102896B0
static void CG_Playerpos_f()
{
    const float *const origin = cg.predictedPlayerState.origin;
    if (cg.nextSnap)
        CG_Printf(0, "Player Position: (%.0f %.0f %.0f)\n", origin[0], origin[1], origin[2]);
}

// jb_mp_s: 0x10289610
static void CG_SetFireMode_f()
{
    if (cgi.commandArgCount() != 2)
    {
        CG_Printf(0, "USAGE: firemode <num>  (Number of shots per burst. Enter 0 for full-auto, 1 for single-shot.)\n");
    }
}

static void CG_Nothing_f()
{
}

static const char *Argument(int32_t index)
{
    return cgi.commandArgCount() > index ? cgi.commandArg(index) : "";
}

// Both drawbone and draw. jb_mp_s: 0x10289820
static void CG_DrawBone_f()
{
    if (cg.nextSnap)
        cgi.setDvar("cg_viewPlayerBone", Argument(1));
}

// ---- effects to look at ----

static struct
{
    char name[64];     // 0x1148FD40, without fx/
    float origin[3];   // 0x1148FD80
    int32_t startTime; // 0x1148FD8C
    int32_t restartTime; // 0x1148FD90: ms, 0: once
} s_testFx;

// jb_mp_s: 0x102A0D90
static void CG_FxSetTestPosition_f()
{
    if (!cg.nextSnap)
        return;
    bg_math::Vec3Mad(cg.refdef.vieworg, 100.0, cg.refdef.viewaxis[0], s_testFx.origin);
    CG_Printf(CON_CHANNEL_EVENTS, "\n\nFX Testing position set to: (%f, %f, %f)\n\n", s_testFx.origin[0],
        s_testFx.origin[1], s_testFx.origin[2]);
}

// jb_mp_s: 0x102A1140
static void CG_PlayTestFx()
{
    static const float axis[3][3] = { { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } };
    const FxEffectDef *effect = cgi.registerEffect(s_testFx.name);
    s_testFx.startTime = cg.oldTime;
    if (effect)
        cgi.playOrientedEffect(effect, cg.oldTime, s_testFx.origin, axis);
}

// jb_mp_s: 0x102A1690
static void CG_FxTest_f()
{
    if (!cg.nextSnap)
        return;
    if (cgi.commandArgCount() < 2)
        CG_Printf(CON_CHANNEL_EVENTS, "Must supply filename from base path.  Optional restart time.\n");
    CG_CopyString(s_testFx.name, Argument(1));
    if (!std::strncmp(s_testFx.name, "fx/", 3))
    {
        CG_PrintError(CON_CHANNEL_EVENTS, "Fx path [%s] must not inclue \"fx/\" \n", s_testFx.name);
        return;
    }
    CG_Printf(CON_CHANNEL_EVENTS, "Spawning Fx %s\n", s_testFx.name);
    CG_PlayTestFx();
    s_testFx.restartTime = cgi.commandArgCount() == 3 ? (int32_t)(std::atof(cgi.commandArg(2)) * 1000.0) : 0;
}

// Each frame. jb_mp_s: 0x102A17B0
void CG_UpdateTestFx()
{
    if (s_testFx.restartTime >= 1 && cg.time > s_testFx.restartTime + s_testFx.startTime)
        CG_PlayTestFx();
}

// ---- shell shocks to look at ----

// jb_mp_s: 0x102898B0
static void CG_ShellShock_f()
{
    if (!cg.nextSnap)
        return;
    const int32_t count = cgi.commandArgCount();
    if (count != 2 && count != 3)
    {
        CG_Printf(0, "USAGE: cg_shellshock <duration> <filename?>\n");
        return;
    }
    if (count == 3 && !CG_LoadShellShock(cgi.commandArg(2), &cg_shellshockParms[0]))
        return;
    cg.testShock.time = cg.time;
    cg.testShock.duration = (int32_t)std::lrint(std::atof(cgi.commandArg(1)) * 1000.0 + 9.313225746154785e-10);
}

// jb_mp_s: 0x10289870. The DLL reads the file into the bg_shock dvars, here it goes straight to the shock for tests.
static void CG_ShellShock_Load_f()
{
    if (!cg.nextSnap)
        return;
    if (cgi.commandArgCount() == 2)
        CG_LoadShellShock(cgi.commandArg(1), &cg_shellshockParms[0]);
    else
        CG_Printf(0, "USAGE: cg_shellshock_load <name>\n");
}

// ---- chat ----

// jb_mp_s: 0x10289A70
static void CG_QuickMessage_f()
{
    if (cg.nextSnap && cg.nextSnap->ps.otherFlags & 4 && cgi.connectionState() == 10)
        cgi.openQuickMessages();
}

// jb_mp_s: 0x10289770, 0x10289710
static void SendVoiceChat(const char *command)
{
    if (!cg.nextSnap || cgi.commandArgCount() != 2)
        return;
    if (cg.nextSnap->ps.pm_type == PM_INTERMISSION || cg.nextSnap->ps.otherFlags & 4)
        cgi.addCommandText(CG_va("cmd %s %s\n", command, cgi.commandArg(1)));
    else
        CG_Printf(0, "%s\n", cgi.localize("CGAME_NOSPECTATORVOICECHAT"));
}

// jb_mp_s: 0x10289AD0. The commands that it adds without a function (kill, give, god, ...) go to the server.
void CG_InitConsoleCommands()
{
    // SUQOS: DEVIATION - no cg_shellshock_save (0x10289A90): it writes the bg_shock dvars into a file, for the makers
    // of the game. There are no such dvars here, and every stock shock file sets all 64 values.
    static const struct
    {
        const char *name;
        void (*function)();
    } commands[] = {
        { "playerpos", CG_Playerpos_f },
        { "viewpos", CG_Viewpos_f },
        { "drawbone", CG_DrawBone_f },
        { "draw", CG_DrawBone_f },
        { "togglescores", CG_ToggleScores_f },
        { "weapprimary", [] { SelectOfType(WEAPINVENTORY_PRIMARY); } },
        { "weapsidearm", [] { SelectOfType(WEAPINVENTORY_SIDEARM); } },
        { "weapnext", CG_NextWeapon_f },
        { "weapprev", CG_PrevWeapon_f },
        { "+actionslot", CG_ActionSlotDown_f },
        { "-actionslot", CG_ActionSlotUp_f },
        { "togglephone", CG_TogglePhone_f },
        { "togglesilencer", CG_ToggleSilencer_f },
        { "fxSetTestPosition", CG_FxSetTestPosition_f },
        { "fxTest", CG_FxTest_f },
        { "cg_shellshock", CG_ShellShock_f },
        { "cg_shellshock_load", CG_ShellShock_Load_f },
        // These four the DLL adds in CL_Init (0x10320BE0)
        { "weaponmenu_down", CG_WeaponMenuCycle_Down },
        { "weaponmenu_up", CG_WeaponMenuCycle_Up },
        { "weaponmenu_option", CG_WeaponMenuCycle_Option },
        { "weaponmenu_select", CG_WeaponMenu_Select },
        { "+firemode", CG_Nothing_f },
        { "-firemode", CG_Nothing_f },
        { "firemode", CG_SetFireMode_f },
        { "grenadenext", CG_Nothing_f },
        { "grenadeprev", CG_Nothing_f },
        { "mp_QuickMessage", CG_QuickMessage_f },
        { "VoiceChat", [] { SendVoiceChat("vsay"); } },
        { "VoiceTeamChat", [] { SendVoiceChat("vsay_team"); } },
        // Those that the server knows
        { "mr", nullptr },
        { "kill", nullptr },
        { "give", nullptr },
        { "take", nullptr },
        { "god", nullptr },
        { "demigod", nullptr },
        { "notarget", nullptr },
        { "noclip", nullptr },
        { "ufo", nullptr },
        { "levelshot", nullptr },
        { "setviewpos", nullptr },
        { "jumptonode", nullptr },
        { "stats", nullptr },
        { "say", nullptr },
        { "say_team", nullptr },
        { "team", nullptr },
        { "follow", nullptr },
        { "callvote", nullptr },
        { "vote", nullptr },
        { "follownext", nullptr },
        { "followprev", nullptr },
        { "printentities", nullptr },
    };
    for (const auto &command : commands)
        cgi.addCommand(command.name, command.function);
}

} // namespace qos
