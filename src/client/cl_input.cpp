// Keys and mouse to user commands, and the message that carries them (cl_input.cpp).

#include "cl_local.h"

#include "server/sv_public.h"
#include "universal/snap_float.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace qos
{

NetDvar cl_nodelta = NetDvarBool("cl_nodelta", false, 0, "The server does not send snapshot deltas");
NetDvar cl_stanceHoldTime =
    NetDvarInt("cl_stanceHoldTime", "300", 0, 1000, 0, "The time to hold the stance button before the player goes prone");
static NetDvar cl_analog_attack_threshold =
    NetDvarFloat("cl_analog_attack_threshold", "0.8", 0.0001, 1, 0, "The threshold before firing");

struct kbutton_t
{
    int32_t down[2];  // the keys that hold it, 0 for none
    int32_t downtime; // com_frameTime
    int32_t msec;     // held in this frame, from keys that went up again
    bool active;
    bool wasPressed; // set on the way down, cleared when it was used
};
static_assert(sizeof(kbutton_t) == 20);

// Their places at 0x112825E8.
enum kbuttonId_t : int32_t
{
    KB_LEFT = 0,
    KB_RIGHT = 1,
    KB_FORWARD = 2,
    KB_BACK = 3,
    KB_LOOKUP = 4,
    KB_LOOKDOWN = 5,
    KB_MOVELEFT = 6,
    KB_MOVERIGHT = 7,
    KB_STRAFE = 8,
    KB_SPEED = 9, // aims
    KB_UP = 10,
    KB_DOWN = 11,
    KB_UP_FREE = 12, // my name: up for a spectator, whatever the stance is
    KB_MLOOK = 13,
    KB_ATTACK = 14,
    KB_BREATH = 15,
    KB_FRAG = 16,
    KB_SMOKE = 17,
    KB_MELEE = 18,
    KB_ACTIVATE = 19,
    KB_RELOAD = 20,
    KB_USE_RELOAD = 21,
    KB_WALK = 22,
    KB_PRONE = 23,
    KB_CROUCH = 24,
    KB_SPRINT = 25,
    KB_NIGHTVISION = 26,
    KB_MELEE_QK = 27, // also the other scope
    KB_COVER = 28,
    KB_COVER_DASH = 29,
    KB_COVER_CORNER = 30,
    KB_COVER_EXIT = 31,
    KB_UNKNOWN_32 = 32, // no command sets it
    KB_JUMP_OR_COVER = 33, // my name: down with every key that jumps or takes cover; nothing reads it
    KB_SCORES = 37,
    NUM_KBUTTONS = 38,
};
static kbutton_t s_buttons[NUM_KBUTTONS];
static bool s_walkToggled;     // 0x111D1BCE
static int32_t s_frameMsec;    // 0x11260BA8: how long the keys of this frame count
static int32_t s_oldFrameTime; // 0x11260B98

constexpr int32_t STANCE_STAND = 0;
constexpr int32_t STANCE_CROUCH = 1;
constexpr int32_t STANCE_PRONE = 2;

void CL_ClearInput()
{
    memset(s_buttons, 0, sizeof(s_buttons));
    s_walkToggled = false;
}

// jb_mp_s: in 0x1031F6A0
void CL_UpdateInputTime()
{
    const int32_t now = cl_engine.frameTime();
    s_frameMsec = now - s_oldFrameTime;
    if (s_frameMsec <= 0)
        s_frameMsec = 1;
    else if (s_frameMsec > 200)
        s_frameMsec = 200;
    s_oldFrameTime = now;
}

// ---------------------------------------------------------------------------------------------------------------------
// Keys

// The arguments of a key command are the key's number and the time. A command that was typed has none.
// jb_mp_s: 0x102FC970
static void IN_KeyDown(kbuttonId_t id, const NetArgs &args)
{
    kbutton_t &button = s_buttons[id];
    const int32_t key = *args[1] ? args.Int(1) : -1;
    if (key == button.down[0] || key == button.down[1])
        return; // repeated
    if (!button.down[0])
        button.down[0] = key;
    else if (!button.down[1])
        button.down[1] = key;
    else
    {
        Net_Printf(NET_CHANNEL_CLIENT, "Three keys down for a button!\n");
        return;
    }
    if (button.active)
        return;
    button.downtime = args.Int(2);
    button.active = true;
    button.wasPressed = true;
}

// jb_mp_s: 0x102FBB60
static void IN_KeyUp(kbuttonId_t id, const NetArgs &args)
{
    kbutton_t &button = s_buttons[id];
    if (!*args[1])
    {
        button.down[0] = button.down[1] = 0;
        button.active = false;
        return;
    }
    const int32_t key = args.Int(1);
    if (button.down[0] == key)
        button.down[0] = 0;
    else if (button.down[1] == key)
        button.down[1] = 0;
    else
        return;
    if (button.down[0] || button.down[1])
        return;
    button.active = false;
    const int32_t upTime = args.Int(2);
    button.msec += upTime ? upTime - button.downtime : s_frameMsec / 2;
}

// The part of the frame the key was down, 0 to 1. jb_mp_s: 0x102FB1F0
static float CL_KeyState(kbuttonId_t id)
{
    kbutton_t &button = s_buttons[id];
    int32_t msec = button.msec;
    button.msec = 0;
    if (button.active)
    {
        const int32_t now = cl_engine.frameTime();
        msec += button.downtime ? now - button.downtime : now;
        button.downtime = now;
    }
    if (msec <= 0)
        return 0.0f;
    if (msec >= s_frameMsec)
        return 1.0f;
    return static_cast<float>(static_cast<double>(msec) / s_frameMsec);
}

static bool IsConnected()
{
    return clc->state >= CA_CONNECTED;
}

static bool IsStanceKeyHeld() // +prone or +movedown: the stance is not toggled then
{
    return s_buttons[KB_PRONE].active || s_buttons[KB_DOWN].active;
}

// The state of the cover. The client game may not run yet.
static uint32_t CoverFlags()
{
    return cls.cgameInitialized ? cl_game.predictedPlayerState()->coverState.flags : 0;
}

static bool IsInCover()
{
    return CoverFlags() & COVER_IN_COVER;
}

using KeyFunction = void (*)(const NetArgs &args);

static void CenterView()
{
    if (IsConnected())
        cl->viewangles[0] = -cl->snap.ps.delta_angles[0];
}

static void IN_CenterView(const NetArgs &) // 0x102FBA10
{
    CenterView();
}

static void IN_MLookDown(const NetArgs &) // 0x102FBC40
{
    s_buttons[KB_MLOOK].active = true;
}

static void IN_MLookUp(const NetArgs &) // 0x102FBC00
{
    if (!IsConnected())
        return;
    s_buttons[KB_MLOOK].active = false;
    if (!cl_freelook.Enabled())
        CenterView();
}

// Jump, or stand up first.
static void JumpOrStandUp(const NetArgs &args)
{
    if (!cl->stance)
        IN_KeyDown(KB_UP, args);
    else if (!IsStanceKeyHeld())
        cl->stance = STANCE_STAND;
}

static void IN_UpDown(const NetArgs &args) // 0x102FCF00
{
    IN_KeyDown(KB_UP_FREE, args);
    if (IsStanceKeyHeld() || !IsConnected())
        return;
    if (cl->stance == STANCE_STAND)
        IN_KeyDown(KB_UP, args);
    else
        --cl->stance;
}

static void IN_RaiseStance(const NetArgs &) // 0x102FB960
{
    if (IsConnected() && !IsStanceKeyHeld() && cl->stance)
        --cl->stance;
}

static void IN_LowerStance(const NetArgs &) // 0x102FB9A0
{
    if (IsConnected() && !IsStanceKeyHeld() && !cl->stance)
        cl->stance = STANCE_CROUCH;
}

static void IN_ToggleCrouch(const NetArgs &) // 0x102FC110
{
    if (!IsStanceKeyHeld())
        cl->stance = cl->stance == STANCE_CROUCH ? STANCE_STAND : STANCE_CROUCH;
}

static void IN_GoCrouch(const NetArgs &) // 0x102FC0F0
{
    if (!IsStanceKeyHeld())
        cl->stance = STANCE_CROUCH;
}

static void HoldStanceKey()
{
    cl->stanceHeld = 1;
    cl->stancePosition = cl->stance;
    cl->stanceTime = cl_engine.frameTime();
}

static void IN_StanceDown(const NetArgs &) // 0x102FBAB0
{
    if (IsStanceKeyHeld() || !IsConnected())
        return;
    HoldStanceKey();
    cl->stance = STANCE_CROUCH;
}

static void IN_StanceUp(const NetArgs &) // 0x102FBA80
{
    if (IsStanceKeyHeld())
        return;
    if (cl->stanceHeld && cl->stancePosition == STANCE_CROUCH)
        cl->stance = STANCE_STAND;
    cl->stanceHeld = 0;
}

static void IN_Stance2Down(const NetArgs &) // 0x102FBA40
{
    if (!IsStanceKeyHeld())
        HoldStanceKey();
}

static void IN_Stance2Up(const NetArgs &args) // 0x102FC150
{
    IN_KeyUp(KB_UP, args);
    if (IsStanceKeyHeld())
        return;
    if (cl->stancePosition == STANCE_CROUCH)
    {
        cl->stance = STANCE_STAND;
        cl->stanceHeld = 0;
    }
    else if (cl->stanceHeld)
        cl->stanceHeld = 2;
}

static void IN_GoStandDown(const NetArgs &args) // 0x102FCB40
{
    if (!IsConnected())
        return;
    IN_KeyDown(KB_JUMP_OR_COVER, args);
    IN_KeyDown(KB_UP_FREE, args);
    if (IsInCover())
    {
        IN_KeyDown(KB_COVER_CORNER, args);
        IN_KeyDown(KB_COVER_DASH, args);
        IN_KeyDown(KB_UP, args);
        return;
    }
    JumpOrStandUp(args);
}

static void IN_GoStand2Down(const NetArgs &args) // 0x102FCAE0
{
    IN_KeyDown(KB_JUMP_OR_COVER, args);
    IN_KeyDown(KB_UP_FREE, args);
    if (IsInCover())
        IN_KeyDown(KB_UP, args);
    else
        JumpOrStandUp(args);
}

static void IN_GoStandCornerDown(const NetArgs &args) // 0x102FCA70
{
    IN_KeyDown(KB_UP_FREE, args);
    if (IsInCover() || s_buttons[KB_COVER].active)
    {
        IN_KeyDown(KB_UP, args);
        IN_KeyDown(KB_COVER_CORNER, args);
    }
    else
        JumpOrStandUp(args);
}

static void IN_CoverDown(const NetArgs &args) // 0x102FCD10
{
    IN_KeyDown(KB_JUMP_OR_COVER, args);
    IN_KeyDown(KB_UP_FREE, args);
    const bool leave = IsInCover() && !(CoverFlags() & COVER_MODE_DASH);
    IN_KeyDown(leave ? KB_COVER_EXIT : KB_COVER, args);
}

static void IN_Cover2Down(const NetArgs &args) // 0x102FCCC0
{
    IN_KeyDown(KB_JUMP_OR_COVER, args);
    IN_KeyDown(KB_UP_FREE, args);
    if (IsInCover() && !(CoverFlags() & COVER_MODE_DASH))
    {
        IN_KeyDown(KB_COVER_DASH, args);
        IN_KeyDown(KB_COVER_CORNER, args);
    }
    else
        IN_KeyDown(KB_COVER, args);
}

static void IN_Cover3Down(const NetArgs &args) // 0x102FCC70
{
    for (const kbuttonId_t id : {KB_JUMP_OR_COVER, KB_UP_FREE, KB_MELEE, KB_COVER_DASH, KB_COVER})
        IN_KeyDown(id, args);
    if (IsInCover() && CoverFlags() & COVER_MODE_MOVE)
        IN_KeyDown(KB_COVER_EXIT, args);
}

static void IN_ToggleCover(const NetArgs &args) // 0x102FCBC0
{
    if (s_buttons[KB_COVER].active)
        IN_KeyUp(KB_COVER, args);
    else
        IN_KeyDown(KB_COVER, args);
}

static void IN_LeaveCover(const NetArgs &args) // 0x102FC140
{
    IN_KeyUp(KB_COVER, args);
}

static void IN_DashDown(const NetArgs &args) // 0x102FCC20
{
    IN_KeyDown(KB_BREATH, args);
    if (!CL_DvarBool("dash_cover_to_cover") || !cls.cgameInitialized
        || cl_game.predictedPlayerState()->groundEntityNum == ENTITYNUM_NONE)
        return;
    if (IsInCover())
        IN_KeyDown(KB_COVER_EXIT, args);
    IN_KeyDown(KB_SPRINT, args);
}

static void IN_DashUp(const NetArgs &args) // 0x102FC1E0
{
    if (clc->state < CA_ACTIVE)
        return;
    IN_KeyUp(KB_COVER_EXIT, args);
    IN_KeyUp(KB_BREATH, args);
    IN_KeyUp(KB_SPRINT, args);
}

static void IN_FragDown(const NetArgs &args) // 0x102FCDC0
{
    if (!IsInCover() || !(CoverFlags() & COVER_MODE_DASH))
        IN_KeyDown(KB_FRAG, args);
}

static void IN_MeleeQkCoverExitDown(const NetArgs &args) // 0x102FCFA0
{
    IN_KeyDown(KB_MELEE, args);
    IN_KeyDown(KB_COVER_EXIT, args);
    if (!cls.cgameInitialized || !cl_game.canUseAltScope()
        || !(cl_game.predictedPlayerState()->pm_flags & PMF_SIGHT_AIMING))
        return;
    if (cl_game.isAltScope())
        IN_KeyUp(KB_MELEE_QK, args);
    else
        IN_KeyDown(KB_MELEE_QK, args);
}

static void IN_ToggleWalk(const NetArgs &) // 0x102FB720
{
    s_walkToggled = !s_walkToggled;
}

static void IN_ToggleADS(const NetArgs &) // 0x102FB9F0
{
    if (IsConnected())
        cl->usingAds = !cl->usingAds;
}

static void IN_LeaveADS(const NetArgs &) // 0x102FB9D0
{
    if (IsConnected())
        cl->usingAds = false;
}

constexpr uint8_t MAX_PLAYER_TYPE = 10;

void CL_SetPlayerType(int32_t type)
{
    cl->playerType = static_cast<uint8_t>(type);
    cl->cmds[cl->cmdNumber & (CMD_BACKUP - 1)].playerType = cl->playerType;
}

int32_t CL_GetPlayerType()
{
    return cl->playerType;
}

static void IN_NextPlayerType(const NetArgs &) // 0x102FB920
{
    CL_SetPlayerType(cl->playerType < MAX_PLAYER_TYPE ? cl->playerType + 1 : 1);
}

static void IN_PreviousPlayerType(const NetArgs &) // 0x102FB8E0
{
    CL_SetPlayerType(cl->playerType > 1 ? cl->playerType - 1 : MAX_PLAYER_TYPE);
}

static void IN_DefaultPlayerType(const NetArgs &) // 0x102FB8C0
{
    CL_SetPlayerType(1);
}

static void IN_FireType(const NetArgs &args) // 0x102FCFF0
{
    if (cls.cgameInitialized)
        cl_game.blockWeaponSelection(100);
    CL_ForwardCommandToServer(args[0]);
}

static int32_t s_weaponMenuTime; // 0x11A9FE70: 0 once the client game took the press as a long one
static bool s_weaponMenuOpen;    // 0x11A9FE6C

static void IN_WeaponMenuDown(const NetArgs &) // 0x102FD5A0
{
    if (!cls.cgameInitialized || cl_game.predictedPlayerState()->pm_type == PM_SPECTATOR)
        return;
    cl_game.openWeaponMenu();
    s_weaponMenuOpen = true;
    s_weaponMenuTime = cl_engine.frameTime();
}

static void IN_WeaponMenuUp(const NetArgs &) // 0x102FD750
{
    if (!cls.cgameInitialized)
        return;
    if (s_weaponMenuTime)
        cl_game.closeWeaponMenu(false);
    else if (s_weaponMenuOpen)
        cl_game.closeWeaponMenu(true);
    s_weaponMenuTime = 0;
    s_weaponMenuOpen = false;
}

static void IN_ScoresDown(const NetArgs &args) // 0x102FD6B0
{
    if (cl_engine.getKeyCatchers() & KEYCATCH_UI)
        return;
    IN_KeyDown(KB_SCORES, args);
    cl_engine.openScoreboard(true);
}

static void IN_ScoresUp(const NetArgs &args) // 0x102FD650
{
    if (cl_engine.getKeyCatchers() & KEYCATCH_UI)
        return;
    IN_KeyUp(KB_SCORES, args);
    cl_engine.openScoreboard(false);
}

static void IN_Nothing(const NetArgs &)
{
}

// Commands that only press or release buttons.
struct KeyCommand
{
    const char *name; // without + or -
    kbuttonId_t down[2];
    int32_t downCount;
    kbuttonId_t up[8];
    int32_t upCount;
    KeyFunction downFunction; // instead of the buttons
    KeyFunction upFunction;
};

static constexpr KeyCommand Key(const char *name, kbuttonId_t id)
{
    return {name, {id}, 1, {id}, 1, nullptr, nullptr};
}
static constexpr KeyCommand Key(const char *name, kbuttonId_t id, kbuttonId_t id2)
{
    return {name, {id, id2}, 2, {id, id2}, 2, nullptr, nullptr};
}
template <typename... Ids>
static constexpr KeyCommand Key(const char *name, KeyFunction downFunction, Ids... up)
{
    return {name, {}, 0, {up...}, sizeof...(up), downFunction, nullptr};
}
static constexpr KeyCommand KeyFunctions(const char *name, KeyFunction downFunction, KeyFunction upFunction)
{
    return {name, {}, 0, {}, 0, downFunction, upFunction};
}

// jb_mp_s: 0x102FD790
static constexpr KeyCommand keyCommands[] = {
    Key("moveup", IN_UpDown, KB_UP_FREE, KB_UP),
    Key("movedown", KB_DOWN),
    Key("left", KB_LEFT),
    Key("right", KB_RIGHT),
    Key("forward", KB_FORWARD),
    Key("back", KB_BACK),
    Key("lookup", KB_LOOKUP),
    Key("lookdown", KB_LOOKDOWN),
    Key("strafe", KB_STRAFE),
    Key("moveleft", KB_MOVELEFT),
    Key("moveright", KB_MOVERIGHT),
    Key("speed", KB_SPEED),
    Key("attack", KB_ATTACK),
    Key("melee", KB_MELEE),
    Key("melee_qk", KB_MELEE, KB_MELEE_QK),
    Key("melee_qk_coverexit", IN_MeleeQkCoverExitDown, KB_MELEE, KB_COVER_EXIT),
    Key("holdbreath", KB_BREATH),
    KeyFunctions("awareness", IN_Nothing, IN_Nothing),
    Key("awareness_breath", KB_BREATH),
    Key("breath_corner", KB_BREATH, KB_COVER_CORNER),
    Key("melee_breath", KB_MELEE, KB_BREATH),
    Key("frag", IN_FragDown, KB_FRAG),
    Key("smoke", KB_SMOKE),
    Key("breath_sprint", KB_BREATH, KB_SPRINT),
    Key("activate", KB_ACTIVATE),
    Key("cover", IN_CoverDown, KB_JUMP_OR_COVER, KB_UP_FREE, KB_UP, KB_COVER, KB_COVER_EXIT),
    Key("cover2", IN_Cover2Down, KB_JUMP_OR_COVER, KB_UP_FREE, KB_UP, KB_COVER, KB_COVER_DASH, KB_COVER_CORNER),
    Key("cover3", IN_Cover3Down, KB_JUMP_OR_COVER, KB_UP_FREE, KB_COVER_DASH, KB_COVER_CORNER, KB_UP, KB_COVER,
        KB_COVER_EXIT, KB_MELEE),
    KeyFunctions("dash", IN_DashDown, IN_DashUp),
    Key("reload", KB_RELOAD),
    Key("usereload", KB_USE_RELOAD),
    Key("use", KB_ACTIVATE),
    Key("walk", KB_WALK),
    Key("walk_breath", KB_WALK, KB_BREATH),
    Key("prone", KB_PRONE),
    KeyFunctions("stance", IN_StanceDown, IN_StanceUp),
    KeyFunctions("stance2", IN_Stance2Down, IN_Stance2Up),
    KeyFunctions("weaponmenu", IN_WeaponMenuDown, IN_WeaponMenuUp),
    KeyFunctions("mlook", IN_MLookDown, IN_MLookUp),
    Key("gostand", IN_GoStandDown, KB_JUMP_OR_COVER, KB_UP_FREE, KB_UP, KB_COVER_DASH, KB_COVER_CORNER),
    Key("gostand2", IN_GoStand2Down, KB_JUMP_OR_COVER, KB_UP_FREE, KB_UP),
    Key("gostand_corner", IN_GoStandCornerDown, KB_UP_FREE, KB_UP, KB_COVER_CORNER),
    Key("sprint", KB_SPRINT),
    Key("nightvision", KB_NIGHTVISION),
    KeyFunctions("playertype", IN_NextPlayerType, IN_PreviousPlayerType),
    Key("altscope", KB_MELEE_QK),
    KeyFunctions("scores", IN_ScoresDown, IN_ScoresUp),
};

struct PlainCommand
{
    const char *name;
    KeyFunction function;
};
static constexpr PlainCommand plainCommands[] = {
    {"centerview", IN_CenterView},
    {"togglewalk", IN_ToggleWalk},
    {"togglecover", IN_ToggleCover},
    {"leavecover", IN_LeaveCover},
    {"toggleads", IN_ToggleADS},
    {"leaveads", IN_LeaveADS},
    {"lowerstance", IN_LowerStance},
    {"raisestance", IN_RaiseStance},
    {"togglecrouch", IN_ToggleCrouch},
    {"toggleprone", IN_Nothing}, // empty in the DLL: nobody lies down with a key in this game
    {"goprone", IN_Nothing},
    {"gocrouch", IN_GoCrouch},
    {"nextfiretype", IN_FireType},
    {"prevfiretype", IN_FireType},
    {"defaultplayertype", IN_DefaultPlayerType},
};

static void RunKeyCommand(const NetArgs &args)
{
    const char *name = args[0];
    for (const KeyCommand &command : keyCommands)
    {
        if (Net_StrICmp(name + 1, command.name))
            continue;
        if (*name == '+')
        {
            if (command.downFunction)
                command.downFunction(args);
            for (int32_t i = 0; i < command.downCount; ++i)
                IN_KeyDown(command.down[i], args);
        }
        else
        {
            if (command.upFunction)
                command.upFunction(args);
            for (int32_t i = 0; i < command.upCount; ++i)
                IN_KeyUp(command.up[i], args);
        }
        return;
    }
}

void CL_InitInput()
{
    static char names[std::size(keyCommands)][2][32]; // a command keeps the pointer to its name
    for (size_t i = 0; i < std::size(keyCommands); ++i)
    {
        Net_Sprintf(names[i][0], "+%s", keyCommands[i].name);
        Net_Sprintf(names[i][1], "-%s", keyCommands[i].name);
        net_host.addCommand(names[i][0], RunKeyCommand);
        net_host.addCommand(names[i][1], RunKeyCommand);
    }
    for (const PlainCommand &command : plainCommands)
        net_host.addCommand(command.name, command.function);
    cl_nodelta.Register();
    cl_stanceHoldTime.Register();
    cl_analog_attack_threshold.Register();
}

// ---------------------------------------------------------------------------------------------------------------------
// What the client game says about the next command

void CL_SetUserCmdWeapons(int32_t weapon, int32_t offHandIndex) // 0x10302490
{
    cl->cgameUserCmdWeapon = weapon;
    cl->cgameUserCmdOffHandIndex = offHandIndex;
}

void CL_SetUserCmdAimValues(const float *kickAngles)
{
    memcpy(cl->cgameKickAngles, kickAngles, sizeof(cl->cgameKickAngles));
}

void CL_SetFOVSensitivityScale(float scale)
{
    cl->cgameFOVSensitivityScale = scale;
}

void CL_CapTurnRate(float maxPitchSpeed, float maxYawSpeed)
{
    cl->cgameMaxPitchSpeed = maxPitchSpeed;
    cl->cgameMaxYawSpeed = maxYawSpeed;
}

void CL_SetExtraButtons(uint32_t buttons)
{
    cl->cgameExtraButtons |= buttons;
}

void CL_SetViewAngle(int32_t axis, float angle)
{
    cl->viewangles[axis] = angle;
}

const float *CL_GetViewAngles()
{
    return cl->viewangles;
}

void CL_SetADS(bool ads) // 0x10302330
{
    cl->usingAds = ads;
}

void CL_SetStance(int32_t stance)
{
    cl->stance = stance;
}

// Stands up, unless a key that is held asks for something else. (in 0x1028C6E0, 0x102C2180 and 0x10456180)
void CL_ResetStance()
{
    if (!IsStanceKeyHeld())
        cl->stance = STANCE_STAND;
}

int32_t CL_GetStance()
{
    return cl->stance;
}

bool CL_IsBreathHeld()
{
    return s_buttons[KB_BREATH].active;
}

// ---------------------------------------------------------------------------------------------------------------------
// Making a command

// jb_mp_s: 0x102FD5D0
void CL_MouseEvent(int32_t dx, int32_t dy)
{
    cl->mouseDx[cl->mouseIndex] += dx;
    cl->mouseDy[cl->mouseIndex] += dy;
}

// jb_mp_s: 0x102FB0C0
static void GetMouseMovement(float *mx, float *my)
{
    if (m_filter.Enabled())
    {
        *mx = static_cast<float>(cl->mouseDx[0] + cl->mouseDx[1]) * 0.5f;
        *my = static_cast<float>(cl->mouseDy[0] + cl->mouseDy[1]) * 0.5f;
    }
    else
    {
        *mx = static_cast<float>(cl->mouseDx[cl->mouseIndex]);
        *my = static_cast<float>(cl->mouseDy[cl->mouseIndex]);
    }
    cl->mouseIndex ^= 1;
    cl->mouseDx[cl->mouseIndex] = 0;
    cl->mouseDy[cl->mouseIndex] = 0;
}

static int8_t ClampMove(int32_t move)
{
    return static_cast<int8_t>(move < -128 ? -128 : move > 127 ? 127 : move);
}

// Turning with keys. jb_mp_s: 0x102FB7D0
static void AdjustAngles()
{
    double seconds = static_cast<float>(cls.realFrametime) * 0.001000000047497451;
    if (s_buttons[KB_SPEED].active)
        seconds *= cl_anglespeedkey.Float();
    const double time = static_cast<float>(seconds);
    const auto turn = [time](float &angle, float speed, kbuttonId_t id, double sign) {
        angle = static_cast<float>(angle + sign * (CL_KeyState(id) * (speed * time)));
    };
    if (!s_buttons[KB_STRAFE].active)
    {
        turn(cl->viewangles[1], cl_yawspeed.Float(), KB_RIGHT, -1.0);
        turn(cl->viewangles[1], cl_yawspeed.Float(), KB_LEFT, 1.0);
    }
    turn(cl->viewangles[0], cl_pitchspeed.Float(), KB_LOOKUP, -1.0);
    turn(cl->viewangles[0], cl_pitchspeed.Float(), KB_LOOKDOWN, 1.0);
}

// jb_mp_s: 0x102FBD80
static void CmdButtons(usercmd_t *cmd)
{
    struct ButtonBit
    {
        kbuttonId_t id;
        uint32_t bit;
    };
    static constexpr ButtonBit bits[] = {
        {KB_ATTACK, BUTTON_ATTACK},
        {KB_FRAG, BUTTON_FRAG},
        {KB_SMOKE, BUTTON_SMOKE},
        {KB_MELEE, BUTTON_MELEE},
        {KB_ACTIVATE, BUTTON_USE},
        {KB_RELOAD, BUTTON_RELOAD},
        {KB_USE_RELOAD, BUTTON_USE_RELOAD},
        {KB_WALK, BUTTON_WALK},
        {KB_PRONE, BUTTON_PRONE},
        {KB_CROUCH, BUTTON_CROUCH},
        {KB_NIGHTVISION, BUTTON_NIGHTVISION},
        {KB_UP, BUTTON_JUMP},
        {KB_MELEE_QK, BUTTON_MELEE_QK},
        {KB_COVER, BUTTON_COVER},
        {KB_COVER_DASH, BUTTON_COVER_DASH},
        {KB_COVER_CORNER, BUTTON_COVER_CORNER},
        {KB_COVER_EXIT, BUTTON_COVER_EXIT},
        {KB_SCORES, BUTTON_SCORES},
    };
    if (cl_game.time() < cl_game.buttonsBlockedUntil())
        return;
    const auto isPressed = [](kbuttonId_t id) {
        kbutton_t &button = s_buttons[id];
        const bool pressed = button.active || button.wasPressed;
        button.wasPressed = false;
        return pressed;
    };
    for (const ButtonBit &entry : bits)
    {
        if (isPressed(entry.id))
            cmd->buttons |= entry.bit;
    }
    if (cl_engine.getKeyCatchers() && !cl_bypassMouseInput.Enabled())
        cmd->buttons |= BUTTON_IN_MENU;
    const pmtype_t pmType = cl->snap.ps.pm_type;
    if (clc->state > CA_CONNECTED && (pmType == PM_NOCLIP || pmType == PM_UFO || pmType == PM_SPECTATOR)
        && isPressed(KB_UP_FREE))
        cmd->buttons |= BUTTON_JUMP;
}

// A long press of the stance key crouches, a short one of +stance2 jumps. jb_mp_s: 0x102FB780
static void UpdateStanceKey(usercmd_t *cmd)
{
    // SUQOS: DEVIATION - of the Client mod: a gamepad has no other key to lie down.
    if (cl->stanceHeld == 1 && cl_engine.isGamepadInUse())
    {
        if (cl_engine.frameTime() - cl->stanceTime < cl_stanceHoldTime.Int())
            return;
        cl->stance = cl->stancePosition == STANCE_PRONE ? STANCE_STAND : STANCE_PRONE;
    }
    else if (cl->stanceHeld == 2)
        cmd->buttons |= BUTTON_JUMP;
    else if (!cl->stanceHeld || cl_engine.frameTime() - cl->stanceTime < cl_stanceHoldTime.Int())
        return;
    else if (cl->stancePosition == STANCE_STAND)
        cl->stance = STANCE_CROUCH;
    cl->stanceHeld = 0;
}

// jb_mp_s: 0x102FB730
static void AddCurrentStance(usercmd_t *cmd)
{
    cmd->buttons &= ~(BUTTON_PRONE | BUTTON_CROUCH | BUTTON_TEMP_STANCE);
    if (cl->stance == STANCE_CROUCH)
        cmd->buttons |= BUTTON_CROUCH;
    else if (cl->stance == STANCE_PRONE)
        cmd->buttons |= BUTTON_PRONE;
}

static void SetButton(usercmd_t *cmd, uint32_t bit, bool set)
{
    cmd->buttons = set ? cmd->buttons | bit : cmd->buttons & ~bit;
}

// jb_mp_s: 0x102FF970
static void KeyMove(usercmd_t *cmd)
{
    cl_game.updateWeaponMenu(&s_weaponMenuTime);

    if (s_buttons[KB_PRONE].active)
        cmd->buttons = (cmd->buttons & ~BUTTON_CROUCH) | BUTTON_PRONE | BUTTON_TEMP_STANCE;
    else if (s_buttons[KB_DOWN].active)
        cmd->buttons = (cmd->buttons & ~BUTTON_PRONE) | BUTTON_CROUCH | BUTTON_TEMP_STANCE;
    else
    {
        UpdateStanceKey(cmd);
        AddCurrentStance(cmd);
    }

    constexpr uint32_t COVER_EX_AIMS = 0x800000;
    const CoverState &cover = cl_game.predictedPlayerState()->coverState;
    if (cover.flags & COVER_IN_COVER && !(cover.flags & COVER_MODE_EXIT_COVER) && cover.cover_ex_flags & COVER_EX_AIMS)
        cl->usingAds = true;

    if (s_buttons[KB_WALK].active)
        s_walkToggled = false; // CmdButtons has set the button
    else
        SetButton(cmd, BUTTON_WALK, s_walkToggled);
    // +speed turns the aiming around, for those who toggle it.
    SetButton(cmd, BUTTON_ADS, s_buttons[KB_SPEED].active != cl->usingAds);

    int32_t side = static_cast<int32_t>(CL_KeyState(KB_MOVERIGHT) * 127.0f);
    side += static_cast<int32_t>(CL_KeyState(KB_MOVELEFT) * -127.0f);
    int32_t forward = static_cast<int32_t>(CL_KeyState(KB_FORWARD) * 127.0f);
    forward += static_cast<int32_t>(CL_KeyState(KB_BACK) * -127.0f);

    if (!s_buttons[KB_BACK].active)
    {
        kbutton_t &sprint = s_buttons[KB_SPRINT];
        const bool sprints = sprint.active || sprint.wasPressed;
        if (sprints && s_walkToggled)
        {
            cmd->buttons &= ~BUTTON_WALK;
            s_walkToggled = false;
        }
        SetButton(cmd, BUTTON_SPRINT, sprints && !s_buttons[KB_WALK].active);
        sprint.wasPressed = false;
    }
    if (s_buttons[KB_STRAFE].active && !(cmd->buttons & BUTTON_SPRINT))
    {
        side += static_cast<int32_t>(CL_KeyState(KB_RIGHT) * 127.0f);
        side += static_cast<int32_t>(CL_KeyState(KB_LEFT) * -127.0f);
    }
    cmd->forwardmove = ClampMove(forward);
    cmd->rightmove = ClampMove(side);
}

static float LimitTurn(float angle, float maxSpeed)
{
    if (maxSpeed <= 0.0f)
        return angle;
    const float limit = static_cast<float>(static_cast<double>(s_frameMsec) * maxSpeed * 0.001000000047497451);
    return angle > limit ? limit : angle < -limit ? -limit : angle;
}

// jb_mp_s: 0x102FC4D0
static void MouseMove(usercmd_t *cmd)
{
    float mx;
    float my;
    GetMouseMovement(&mx, &my);
    if (!s_frameMsec)
        return;
    const float rate = sqrtf(mx * mx + my * my) / static_cast<float>(s_frameMsec);
    const float unscaled = static_cast<float>((double)cl_mouseAccel.Float() * rate + input_viewSensitivity.Float());
    const float sensitivity = unscaled * cl->cgameFOVSensitivityScale;
    if (rate != 0.0f && cl_showMouseRate.Enabled())
        Net_Printf(NET_CHANNEL_CLIENT, "%f : %f\n", rate, sensitivity);
    if (cl->snap.ps.pm_flags & PMF_FROZEN)
        return;

    mx *= sensitivity;
    my *= sensitivity;
    if (mx != 0.0f || my != 0.0f)
    {
        const bool strafe = s_buttons[KB_STRAFE].active;
        if (strafe)
            cmd->rightmove = ClampMove(cmd->rightmove + SnapFloatToInt(m_side.Float() * mx));
        else
            cl->viewangles[1] -= LimitTurn(m_yaw.Float() * mx, cl->cgameMaxYawSpeed);
        if ((s_buttons[KB_MLOOK].active || cl_freelook.Enabled()) && !strafe)
        {
            const float invert = input_invertPitch.Enabled() ? -1.0f : 1.0f;
            cl->viewangles[0] += LimitTurn(invert * m_pitch.Float() * my, cl->cgameMaxPitchSpeed);
        }
        else
            cmd->forwardmove = ClampMove(cmd->forwardmove - SnapFloatToInt(m_forward.Float() * my));
    }

    CLAimAssist aim = {};
    aim.deltaTime = static_cast<float>(cls.realFrametime) * 0.001f;
    aim.buttons = cmd->buttons;
    memcpy(aim.viewAngles, cl->viewangles, sizeof(aim.viewAngles));
    cl_engine.updateAim(&aim);
    cl->viewangles[0] = aim.viewAngles[0];
    cl->viewangles[1] = aim.viewAngles[1];
    cmd->meleeChargeYaw = aim.meleeChargeYaw;
    cmd->meleeChargeDist = aim.meleeChargeDist;
    cl_engine.addGamepadMove(cmd, cl->viewangles, aim.deltaTime);
}

static int32_t AngleToShort(double angle)
{
    return static_cast<uint16_t>(static_cast<int32_t>(angle * 182.04444885253906));
}

// jb_mp_s: 0x102FBC80
static void FinishMove(usercmd_t *cmd)
{
    cmd->weapon = static_cast<uint8_t>(cl->cgameUserCmdWeapon);
    cmd->offHandIndex = static_cast<uint8_t>(cl->cgameUserCmdOffHandIndex);
    cmd->playerType = cl->playerType;
    cmd->serverTime = cl->serverTime;
    if (cmd->serverTime - cl->snap.serverTime > 5000)
        cmd->serverTime = cl->snap.serverTime + 5000;
    for (int32_t i = 0; i < 3; ++i)
        cmd->angles[i] = AngleToShort((double)cl->viewangles[i] + cl->cgameKickAngles[i]);
    cmd->buttons |= cl->cgameExtraButtons;
    cl->cgameExtraButtons = 0;
    if (cl_game.isDrivingVehicle())
    {
        float pitch;
        float yaw;
        cl_game.vehicleViewAngles(&pitch, &yaw);
        cmd->angles[0] = AngleToShort(pitch);
        cmd->angles[1] = AngleToShort(yaw);
        cmd->angles[2] = 0;
    }
}

// jb_mp_s: 0x102FFB80
static usercmd_t CreateCmd()
{
    const float oldPitch = cl->viewangles[0];
    AdjustAngles();
    usercmd_t cmd = {};

    const int32_t catchers = cl_engine.getKeyCatchers();
    if (catchers & KEYCATCH_LOCATION_SELECTION)
    {
        if (cl_game.predictedPlayerState()->locationSelectionInfo)
        {
            AddCurrentStance(&cmd);
            FinishMove(&cmd);
            return cmd;
        }
        cl_engine.setKeyCatchers(catchers & ~KEYCATCH_LOCATION_SELECTION);
    }

    CmdButtons(&cmd);
    cl_game.setAltScope(cmd.buttons & BUTTON_MELEE_QK);
    KeyMove(&cmd);
    MouseMove(&cmd);
    if (cl->viewangles[0] - oldPitch > 90.0f)
        cl->viewangles[0] = oldPitch + 90.0f;
    else if (oldPitch - cl->viewangles[0] > 90.0f)
        cl->viewangles[0] = oldPitch - 90.0f;
    if (cl_game.isDrivingVehicle())
    {
        cmd.buttons &= ~(BUTTON_ATTACK | BUTTON_WALK | BUTTON_ADS | BUTTON_FRAG | BUTTON_SMOKE);
    }
    FinishMove(&cmd);
    return cmd;
}

// jb_mp_s: 0x102FFCB0
void CL_CreateNewCommands()
{
    if (clc->state < CA_PRIMED)
        return;
    ++cl->cmdNumber;
    cl->cmds[cl->cmdNumber & (CMD_BACKUP - 1)] = CreateCmd();
}

// jb_mp_s: 0x102FFD30
void CL_CreateGameCommand()
{
    if (clc->state != CA_ACTIVE)
        return;
    cl_engine.updateMouse();
    CL_CreateNewCommands();
}

// jb_mp_s: 0x103024C0
int32_t CL_GetCurrentCmdNumber()
{
    return cl->cmdNumber;
}

// jb_mp_s: 0x103024D0
bool CL_GetUserCmd(int32_t cmdNumber, usercmd_t *cmd)
{
    if (cmdNumber > cl->cmdNumber)
        Net_Error(NET_ERR_DROP, "\025CL_GetUserCmd: %i >= %i", cmdNumber, cl->cmdNumber);
    if (cmdNumber <= cl->cmdNumber - CMD_BACKUP)
        return false;
    *cmd = cl->cmds[cmdNumber & (CMD_BACKUP - 1)];
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Sending

// jb_mp_s: 0x102FB660
bool CL_ReadyToSendPacket()
{
    if (clc->state == CA_CINEMATIC || clc->state == CA_LOGO)
        return false;
    if (clc->state != CA_ACTIVE && clc->state != CA_PRIMED && cls.realtime - clc->lastPacketSentTime < 1000)
        return false; // only so that the server does not drop us
    if (Sys_IsLANAddress(clc->netchan.remoteAddress))
        return true;
    const outPacket_t &last = cl->outPackets[(clc->netchan.outgoingSequence - 1) & (PACKET_BACKUP - 1)];
    return cls.realtime - last.realtime >= 1000 / cl_maxpackets.Int();
}

// jb_mp_s: 0x102FD030
void CL_WritePacket()
{
    if (clc->state == CA_CINEMATIC || clc->state == CA_LOGO)
        return;

    uint8_t data[MAX_CLIENT_MSGLEN];
    msg_t msg;
    MSG_Init(&msg, data, sizeof(data));
    usercmd_t oldCmd;
    MSG_SetDefaultUserCmd(&cl->snap.ps, &oldCmd);

    for (int32_t i = clc->reliableAcknowledge + 1; i <= clc->reliableSequence; ++i)
    {
        MSG_WriteBits(&msg, clc_clientCommand, CLC_OP_BITS);
        MSG_WriteLong(&msg, i);
        MSG_WriteString(&msg, clc->reliableCommands[i & (MAX_RELIABLE_COMMANDS - 1)]);
    }

    // The commands since the last message, and those of cl_packetdup messages before it once more.
    const outPacket_t &oldPacket =
        cl->outPackets[(clc->netchan.outgoingSequence - cl_packetdup.Int() - 1) & (PACKET_BACKUP - 1)];
    int32_t count = cl->cmdNumber - oldPacket.cmdNumber;
    if (count > MAX_PACKET_USERCMDS)
    {
        count = MAX_PACKET_USERCMDS;
        Net_Printf(NET_CHANNEL_CLIENT, "MAX_PACKET_USERCMDS\n");
    }
    if (count >= 1)
    {
        if (cl_showSend.Enabled())
            Net_Printf(NET_CHANNEL_CLIENT, "(%i)", count);
        const bool delta =
            !cl_nodelta.Enabled() && cl->snap.valid && clc->serverMessageSequence == cl->snap.messageNum;
        MSG_WriteBits(&msg, delta ? clc_move : clc_moveNoDelta, CLC_OP_BITS);
        MSG_WriteByte(&msg, count);
        const int32_t key = MSG_GetUsercmdKey(clc->checksumFeed, clc->serverMessageSequence,
            clc->serverCommands[clc->serverCommandSequence & (MAX_RELIABLE_COMMANDS - 1)]);
        for (int32_t i = cl->cmdNumber - count + 1; i <= cl->cmdNumber; ++i)
        {
            const usercmd_t &cmd = cl->cmds[i & (CMD_BACKUP - 1)];
            MSG_WriteDeltaUsercmdKey(&msg, key, &oldCmd, &cmd);
            oldCmd = cmd;
        }
        int32_t origin[3];
        memcpy(origin, cl->cgameOrigin, sizeof(origin));
        for (const int32_t value : origin)
            MSG_WriteLong(&msg, value);
        MSG_WriteLong(&msg, cl->cgamePredictedDataServerTime);
        CL_SavePredictedState();
    }
    MSG_WriteBits(&msg, clc_EOF, CLC_OP_BITS);

    uint8_t packet[MAX_CLIENT_MSGLEN];
    msg_t header;
    MSG_Init(&header, packet, sizeof(packet));
    MSG_WriteByte(&header, cl->serverId);
    MSG_WriteLong(&header, clc->serverMessageSequence);
    MSG_WriteLong(&header, clc->serverCommandSequence);
    // SUQOS: DEVIATION - the DLL does not look whether the message is complete.
    const int32_t size = msg.overflowed
        ? -1
        : MSG_WriteBitsCompress(data, msg.cursize, packet + header.cursize, sizeof(packet) - header.cursize);
    if (size < 0)
        Net_Error(NET_ERR_DROP, "Overflow compressed msg buf in CL_WritePacket()");
    const size_t packetSize = static_cast<size_t>(header.cursize) + size;

    cl->outPackets[clc->netchan.outgoingSequence & (PACKET_BACKUP - 1)] = {
        cl->cmdNumber, oldCmd.serverTime, cls.realtime};
    clc->lastPacketSentTime = cls.realtime;
    if (cl_showSend.Enabled())
    {
        Net_Printf(NET_CHANNEL_CLIENT, "%i to %s\n", static_cast<int32_t>(packetSize),
            NET_AdrToString(clc->netchan.remoteAddress));
    }
    if (!Netchan_Transmit(&clc->netchan, {packet, packetSize}) && !cls.disconnecting)
        Net_Error(NET_ERR_DROP, "EXE_SERVER_DISCONNECTED");
    while (clc->netchan.unsentFragments)
        Netchan_TransmitNextFragment(&clc->netchan);
}

} // namespace qos
