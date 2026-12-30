// The animations of a player in cover. They do not come from the animation script: the code picks each one by the
// state of the cover, and an AnimationPlayer plays them in layers. This runs in the client game, from the entity
// state. jb_mp_s: 0x101E6EF0 to 0x101EC160.

#include "bg_cover_local.h"
#include "xanim/anim_player.h"

#include <cmath>
#include <cstring>
#include <string>

namespace qos
{

using namespace bg_math;

// ---- the tables ----

enum CoverAnimSide : int32_t // my names
{
    COVERSIDE_MIDDLE = 1,
    COVERSIDE_RIGHT = 2,
    COVERSIDE_LEFT = 3,
};

enum CoverAnimStance : int32_t // my names
{
    COVERSTANCE_STAND = 1,
    COVERSTANCE_CROUCH = 2,
    COVERSTANCE_LOW = 3,
};

enum CoverAnimAction : int32_t // my names
{
    COVERACTION_ENTER = 1,
    COVERACTION_IDLE = 4,
    COVERACTION_WALK = 5,
    COVERACTION_MOVE_AIM = 7,
    COVERACTION_MOVE_AIM_WALK = 8,
    COVERACTION_PEEK = 9,
    COVERACTION_AIM = 10,
    COVERACTION_DASH = 11,
    COVERACTION_FIRE = 12,
    COVERACTION_RELOAD = 13,
    COVERACTION_BLIND_AIM = 14,
    COVERACTION_GRENADE = 15,
    COVERACTION_16 = 16, // the fade times ask for 16 and 17, which no animation has
    COVERACTION_17 = 17,
    COVERACTION_DROP_WEAPON = 18,
    COVERACTION_RAISE_WEAPON = 19,
};

enum CoverAnimWeapon : int32_t // the endings of the names
{
    COVERWEAPON_PISTOL = 0,      // P99
    COVERWEAPON_UNARMED = 1,     // UN
    COVERWEAPON_FOREGRIP = 2,    // FG
    COVERWEAPON_RIFLE = 3,       // RFL
    COVERWEAPON_BIG_FOREGRIP = 4, // BFG
};

struct CoverAnimInfo
{
    const char *name; // without the ending
    CoverAnimSide side;
    CoverAnimStance stance;
    int32_t action; // CoverAnimAction
    const char *weapon[5];
};

// The animations of cover, as the DLL has them. Included by bg_cover_animation.cpp.

// jb_mp_s: 0x10562960. The whole body; the numbers are used in bg_cover_animation.cpp.
static constexpr CoverAnimInfo coverAnims[] = {
    { "INVALID", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 0
    { "Bnd_CnrRtTns_Stnd_Enter2Peek", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 1
    { "Bnd_CnrLtTns_Stnd_Enter2Peek", COVERSIDE_LEFT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 2
    { "Bnd_CnrRtTns_Stnd_Enter2CrchPeek", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 3
    { "Bnd_CnrLtTns_Stnd_Enter2CrchPeek", COVERSIDE_LEFT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 4
    { "Bnd_CnrRtTns_Crch_Enter2CrchPeek", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 5
    { "Bnd_CnrLtTns_Crch_Enter2CrchPeek", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 6
    { "Bnd_CnrRtTns_Stnd_Enter2Idl", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 7
    { "Bnd_CnrLtTns_Stnd_Enter2Idl", COVERSIDE_LEFT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 8
    { "Bnd_CnrRtTns_Crch_Enter2CrchIdl", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 9
    { "Bnd_CnrLtTns_Crch_Enter2CrchIdl", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 10
    { "Bnd_CnrRt_Stnd_CoplanarIn", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 11
    { "Bnd_CnrLt_Stnd_CoplanarIn", COVERSIDE_LEFT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 12
    { "Bnd_CnrRt_Crch_CoplanarIn", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 13
    { "Bnd_CnrLt_Crch_CoplanarIn", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 14
    { "Bnd_CnrRt_Stnd_CoplanarDoorIn", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 15
    { "Bnd_CnrLt_Stnd_CoplanarDoorIn", COVERSIDE_LEFT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 16
    { "Bnd_CnrRt_Stnd_SlideIn", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 17
    { "Bnd_CnrRt_Stnd_SlideIn_Rt70", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 18
    { "Bnd_CnrRt_Stnd_SlideIn_Lt70", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 19
    { "Bnd_CnrLt_Stnd_SlideIn", COVERSIDE_LEFT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 20
    { "Bnd_CnrLt_Stnd_SlideIn_Rt70", COVERSIDE_LEFT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 21
    { "Bnd_CnrLt_Stnd_SlideIn_Lt70", COVERSIDE_LEFT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 22
    { "Bnd_CnrRt_Crch_SlideIn", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 23
    { "Bnd_CnrRt_Crch_SlideIn_Rt70", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 24
    { "Bnd_CnrRt_Crch_SlideIn_Lt70", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 25
    { "Bnd_CnrLt_Crch_SlideIn", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 26
    { "Bnd_CnrLt_Crch_SlideIn_Rt70", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 27
    { "Bnd_CnrLt_Crch_SlideIn_Lt70", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 28
    { "Bnd_CnrRt_Crch_SlideIn_B", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 29
    { "Bnd_CnrRt_Crch_SlideIn_B_Rt70", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 30
    { "Bnd_CnrRt_Crch_SlideIn_B_Lt70", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 31
    { "Bnd_CnrLt_Crch_SlideIn_B", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 32
    { "Bnd_CnrLt_Crch_SlideIn_B_Rt70", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 33
    { "Bnd_CnrLt_Crch_SlideIn_B_Lt70", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 34
    { "Bnd_CnrRt_Stnd_SlideStop", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 35
    { "Bnd_CnrRt_Stnd_SlideStop_Rt70", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 36
    { "Bnd_CnrRt_Stnd_SlideStop_Lt70", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 37
    { "Bnd_CnrLt_Stnd_SlideStop", COVERSIDE_LEFT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 38
    { "Bnd_CnrLt_Stnd_SlideStop_Rt70", COVERSIDE_LEFT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 39
    { "Bnd_CnrLt_Stnd_SlideStop_Lt70", COVERSIDE_LEFT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 40
    { "Bnd_CnrRt_Crch_SlideStop", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 41
    { "Bnd_CnrRt_Crch_SlideStop_Rt70", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 42
    { "Bnd_CnrRt_Crch_SlideStop_Lt70", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 43
    { "Bnd_CnrLt_Crch_SlideStop", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 44
    { "Bnd_CnrLt_Crch_SlideStop_Rt70", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 45
    { "Bnd_CnrLt_Crch_SlideStop_Lt70", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 46
    { "Bnd_CnrRt_Crch_SlideStop_B", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 47
    { "Bnd_CnrRt_Crch_SlideStop_B_Rt70", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 48
    { "Bnd_CnrRt_Crch_SlideStop_B_Lt70", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 49
    { "Bnd_CnrLt_Crch_SlideStop_B", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 50
    { "Bnd_CnrLt_Crch_SlideStop_B_Rt70", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 51
    { "Bnd_CnrLt_Crch_SlideStop_B_Lt70", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 52
    { "NOA_End_Of_Slides", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 53
    { "Bnd_CnrMid_Stnd_Idl", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 54
    { "Bnd_CnrMid_Crch_Idl", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 55
    { "Bnd_CnrRt_Stnd_Idl", COVERSIDE_RIGHT, COVERSTANCE_STAND, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 56
    { "Bnd_CnrRt_Stnd_Idl_A", COVERSIDE_RIGHT, COVERSTANCE_STAND, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 57
    { "Bnd_CnrRt_Stnd_Idl_B", COVERSIDE_RIGHT, COVERSTANCE_STAND, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 58
    { "Bnd_CnrRt_Stnd_Idl_C", COVERSIDE_RIGHT, COVERSTANCE_STAND, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 59
    { "Bnd_CnrRt_Crch_Idl", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 60
    { "Bnd_CnrRt_Crch_Idl_A", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 61
    { "Bnd_CnrRt_Crch_Idl_B", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 62
    { "Bnd_CnrRt_Crch_Idl_C", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 63
    { "Bnd_CnrRtLoc_Stnd_WlkFd", COVERSIDE_RIGHT, COVERSTANCE_STAND, 5, { "P99", "UN", "FG", "RFL", "BFG" } }, // 64
    { "Bnd_CnrRtLoc_Crch_WlkFd", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 5, { "P99", "UN", "FG", "RFL", "BFG" } }, // 65
    { "Bnd_CnrRtLoc_Stnd_WlkBk", COVERSIDE_RIGHT, COVERSTANCE_STAND, 5, { "P99", "UN", "FG", "RFL", "FG" } }, // 66
    { "Bnd_CnrRtLoc_Crch_WlkBk", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 5, { "P99", "UN", "FG", "RFL", "FG" } }, // 67
    { "Bnd_CnrLt_Stnd_Idl", COVERSIDE_LEFT, COVERSTANCE_STAND, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 68
    { "Bnd_CnrLt_Stnd_Idl_A", COVERSIDE_LEFT, COVERSTANCE_STAND, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 69
    { "Bnd_CnrLt_Stnd_Idl_B", COVERSIDE_LEFT, COVERSTANCE_STAND, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 70
    { "Bnd_CnrLt_Stnd_Idl_C", COVERSIDE_LEFT, COVERSTANCE_STAND, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 71
    { "Bnd_CnrLt_Crch_Idl", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 72
    { "Bnd_CnrLt_Crch_Idl_A", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 73
    { "Bnd_CnrLt_Crch_Idl_B", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 74
    { "Bnd_CnrLt_Crch_Idl_C", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 4, { "P99", "UN", "FG", "RFL", "BFG" } }, // 75
    { "Bnd_CnrLtLoc_Stnd_WlkFd", COVERSIDE_LEFT, COVERSTANCE_STAND, 5, { "P99", "UN", "FG", "RFL", "BFG" } }, // 76
    { "Bnd_CnrLtLoc_Crch_WlkFd", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 5, { "P99", "UN", "FG", "RFL", "BFG" } }, // 77
    { "Bnd_CnrLtLoc_Stnd_WlkBk", COVERSIDE_LEFT, COVERSTANCE_STAND, 5, { "P99", "UN", "FG", "RFL", "FG" } }, // 78
    { "Bnd_CnrLtLoc_Crch_WlkBk", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 5, { "P99", "UN", "FG", "RFL", "FG" } }, // 79
    { "Bnd_CnrRt_Stnd_AimFdIdl", COVERSIDE_RIGHT, COVERSTANCE_STAND, 7, { "P99", "UN", "FG", "RFL", "BFG" } }, // 80
    { "Bnd_CnrRt_Crch_AimFdIdl", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 7, { "P99", "UN", "FG", "RFL", "BFG" } }, // 81
    { "Bnd_CnrRt_Stnd_AimFdIdl_Retracted", COVERSIDE_RIGHT, COVERSTANCE_STAND, 7, { "P99", "UN", "FG", "RFL", "BFG" } }, // 82
    { "Bnd_CnrRt_Crch_AimFdIdl_Retracted", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 7, { "P99", "UN", "FG", "RFL", "BFG" } }, // 83
    { "Bnd_CnrRtLoc_Stnd_AimWlkFd", COVERSIDE_RIGHT, COVERSTANCE_STAND, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 84
    { "Bnd_CnrRtLoc_Crch_AimWlkFd", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 85
    { "Bnd_CnrRtLoc_Stnd_AimWlkFd_Retracted", COVERSIDE_RIGHT, COVERSTANCE_STAND, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 86
    { "Bnd_CnrRtLoc_Crch_AimWlkFd_Retracted", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 87
    { "Bnd_CnrRtLoc_Stnd_AimWlkBk", COVERSIDE_RIGHT, COVERSTANCE_STAND, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 88
    { "Bnd_CnrRtLoc_Crch_AimWlkBk", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 89
    { "Bnd_CnrRtLoc_Stnd_AimWlkBk_Retracted", COVERSIDE_RIGHT, COVERSTANCE_STAND, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 90
    { "Bnd_CnrRtLoc_Crch_AimWlkBk_Retracted", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 91
    { "Bnd_CnrLt_Stnd_AimFdIdl", COVERSIDE_LEFT, COVERSTANCE_STAND, 7, { "P99", "UN", "FG", "RFL", "BFG" } }, // 92
    { "Bnd_CnrLt_Crch_AimFdIdl", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 7, { "P99", "UN", "FG", "RFL", "BFG" } }, // 93
    { "Bnd_CnrLt_Stnd_AimFdIdl_Retracted", COVERSIDE_LEFT, COVERSTANCE_STAND, 7, { "P99", "UN", "FG", "RFL", "BFG" } }, // 94
    { "Bnd_CnrLt_Crch_AimFdIdl_Retracted", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 7, { "P99", "UN", "FG", "RFL", "BFG" } }, // 95
    { "Bnd_CnrLtLoc_Stnd_AimWlkFd", COVERSIDE_LEFT, COVERSTANCE_STAND, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 96
    { "Bnd_CnrLtLoc_Crch_AimWlkFd", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 97
    { "Bnd_CnrLtLoc_Stnd_AimWlkFd_Retracted", COVERSIDE_LEFT, COVERSTANCE_STAND, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 98
    { "Bnd_CnrLtLoc_Crch_AimWlkFd_Retracted", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 99
    { "Bnd_CnrLtLoc_Stnd_AimWlkBk", COVERSIDE_LEFT, COVERSTANCE_STAND, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 100
    { "Bnd_CnrLtLoc_Crch_AimWlkBk", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 101
    { "Bnd_CnrLtLoc_Stnd_AimWlkBk_Retracted", COVERSIDE_LEFT, COVERSTANCE_STAND, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 102
    { "Bnd_CnrLtLoc_Crch_AimWlkBk_Retracted", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 8, { "P99", "UN", "FG", "RFL", "BFG" } }, // 103
    { "Bnd_CnrRt_Stnd_PeekIdl", COVERSIDE_RIGHT, COVERSTANCE_STAND, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 104
    { "Bnd_CnrRt_Stnd_PeekIdl_A", COVERSIDE_RIGHT, COVERSTANCE_STAND, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 105
    { "Bnd_CnrRt_Stnd_PeekIdl_B", COVERSIDE_RIGHT, COVERSTANCE_STAND, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 106
    { "Bnd_CnrRt_Stnd_PeekIdl_C", COVERSIDE_RIGHT, COVERSTANCE_STAND, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 107
    { "Bnd_CnrRt_Crch_PeekIdl", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 108
    { "Bnd_CnrRt_Crch_PeekIdl_A", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 109
    { "Bnd_CnrRt_Crch_PeekIdl_B", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 110
    { "Bnd_CnrRt_Crch_PeekIdl_C", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 111
    { "Bnd_CnrLt_Stnd_PeekIdl", COVERSIDE_LEFT, COVERSTANCE_STAND, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 112
    { "Bnd_CnrLt_Stnd_PeekIdl_A", COVERSIDE_LEFT, COVERSTANCE_STAND, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 113
    { "Bnd_CnrLt_Stnd_PeekIdl_B", COVERSIDE_LEFT, COVERSTANCE_STAND, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 114
    { "Bnd_CnrLt_Stnd_PeekIdl_C", COVERSIDE_LEFT, COVERSTANCE_STAND, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 115
    { "Bnd_CnrLt_Crch_PeekIdl", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 116
    { "Bnd_CnrLt_Crch_PeekIdl_A", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 117
    { "Bnd_CnrLt_Crch_PeekIdl_B", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 118
    { "Bnd_CnrLt_Crch_PeekIdl_C", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 9, { "P99", "UN", "FG", "RFL", "BFG" } }, // 119
    { "Bnd_CnrRt_Stnd_AimMid", COVERSIDE_RIGHT, COVERSTANCE_STAND, 10, { "P99", "UN", "FG", "RFL", "BFG" } }, // 120
    { "Bnd_CnrRt_Stnd_AimMid_Retracted", COVERSIDE_RIGHT, COVERSTANCE_STAND, 10, { "P99", "UN", "FG", "RFL", "BFG" } }, // 121
    { "Bnd_CnrRt_Crch_AimMid", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 10, { "P99", "UN", "FG", "RFL", "BFG" } }, // 122
    { "Bnd_CnrRt_Crch_AimMid_Retracted", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 10, { "P99", "UN", "FG", "RFL", "BFG" } }, // 123
    { "Bnd_CnrLt_Stnd_AimMid", COVERSIDE_LEFT, COVERSTANCE_STAND, 10, { "P99", "UN", "FG", "RFL", "BFG" } }, // 124
    { "Bnd_CnrLt_Stnd_AimMid_Retracted", COVERSIDE_LEFT, COVERSTANCE_STAND, 10, { "P99", "UN", "FG", "RFL", "BFG" } }, // 125
    { "Bnd_CnrLt_Crch_AimMid", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 10, { "P99", "UN", "FG", "RFL", "BFG" } }, // 126
    { "Bnd_CnrLt_Crch_AimMid_Retracted", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 10, { "P99", "UN", "FG", "RFL", "BFG" } }, // 127
    { "Bnd_CnrRt_Stnd_BlndAim", COVERSIDE_RIGHT, COVERSTANCE_STAND, 14, { "P99", "UN", "FG", "RFL", "BFG" } }, // 128
    { "Bnd_CnrRt_Crch_BlndAim", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 14, { "P99", "UN", "FG", "RFL", "BFG" } }, // 129
    { "Bnd_CnrLt_Stnd_BlndAim", COVERSIDE_LEFT, COVERSTANCE_STAND, 14, { "P99", "UN", "FG", "RFL", "BFG" } }, // 130
    { "Bnd_CnrLt_Crch_BlndAim", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 14, { "P99", "UN", "FG", "RFL", "BFG" } }, // 131
    { "Bnd_CnrRt_Stnd_FireMid", COVERSIDE_RIGHT, COVERSTANCE_STAND, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 132
    { "Bnd_CnrRt_Crch_FireMid", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 133
    { "Bnd_CnrLt_Stnd_FireMid", COVERSIDE_LEFT, COVERSTANCE_STAND, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 134
    { "Bnd_CnrLt_Crch_FireMid", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 135
    { "Bnd_CnrRt_Stnd_BlndFire", COVERSIDE_RIGHT, COVERSTANCE_STAND, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 136
    { "Bnd_CnrRt_Crch_BlndFire", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 137
    { "Bnd_CnrLt_Stnd_BlndFire", COVERSIDE_LEFT, COVERSTANCE_STAND, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 138
    { "Bnd_CnrLt_Crch_BlndFire", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 139
    { "Bnd_CnrRt_LwCvr_BlndFire", COVERSIDE_RIGHT, COVERSTANCE_LOW, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 140
    { "Bnd_CnrLt_LwCvr_BlndFire", COVERSIDE_LEFT, COVERSTANCE_LOW, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 141
    { "Bnd_CnrRt_LwCvr_AimMid", COVERSIDE_RIGHT, COVERSTANCE_LOW, 10, { "P99", "UN", "FG", "RFL", "BFG" } }, // 142
    { "Bnd_CnrLt_LwCvr_AimMid", COVERSIDE_LEFT, COVERSTANCE_LOW, 10, { "P99", "UN", "FG", "RFL", "BFG" } }, // 143
    { "Bnd_CnrRt_LwCvr_FireMid", COVERSIDE_RIGHT, COVERSTANCE_LOW, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 144
    { "Bnd_CnrLt_LwCvr_FireMid", COVERSIDE_LEFT, COVERSTANCE_LOW, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 145
    { "Bnd_CnrMid_LwCvr_BlndAim", COVERSIDE_MIDDLE, COVERSTANCE_LOW, 14, { "P99", "UN", "FG", "RFL", "BFG" } }, // 146
    { "Bnd_CnrRt_LwCvr_BlndAim", COVERSIDE_RIGHT, COVERSTANCE_LOW, 14, { "P99", "UN", "FG", "RFL", "BFG" } }, // 147
    { "Bnd_CnrLt_LwCvr_BlndAim", COVERSIDE_LEFT, COVERSTANCE_LOW, 14, { "P99", "UN", "FG", "RFL", "BFG" } }, // 148
    { "Bnd_CnrLtTns_LwCvr_BlndFire2Idl", COVERSIDE_RIGHT, COVERSTANCE_LOW, 14, { "P99", "P99", "P99", "P99", "P99" } }, // 149
    { "Bnd_CnrLtTns_LwCvr_Idl2BlndFire", COVERSIDE_LEFT, COVERSTANCE_LOW, 4, { "P99", "P99", "P99", "P99", "P99" } }, // 150
    { "Bnd_CnrRtLoc_LwCvr_StrafeRt", COVERSIDE_RIGHT, COVERSTANCE_LOW, 5, { "P99", "UN", "FG", "RFL", "BFG" } }, // 151
    { "Bnd_CnrRtLoc_LwCvr_StrafeLt", COVERSIDE_RIGHT, COVERSTANCE_LOW, 5, { "P99", "UN", "FG", "RFL", "BFG" } }, // 152
    { "Bnd_CnrLtLoc_LwCvr_StrafeRt", COVERSIDE_LEFT, COVERSTANCE_LOW, 5, { "P99", "UN", "FG", "RFL", "BFG" } }, // 153
    { "Bnd_CnrLtLoc_LwCvr_StrafeLt", COVERSIDE_LEFT, COVERSTANCE_LOW, 5, { "P99", "UN", "FG", "RFL", "BFG" } }, // 154
    { "Bnd_CnrRt_LwCvr_StrafeFireMid", COVERSIDE_RIGHT, COVERSTANCE_LOW, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 155
    { "Bnd_CnrLt_LwCvr_StrafeFireMid", COVERSIDE_RIGHT, COVERSTANCE_LOW, 12, { "P99", "UN", "FG", "RFL", "BFG" } }, // 156
    { "Bnd_Cnr_Stnd_Dash", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 11, { "P99", "UN", "FG", "RFL", "BFG" } }, // 157
    { "Bnd_CnrRt_Stnd_DashFinish", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 158
    { "Bnd_CnrRt_Crch_DashFinish", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 159
    { "Bnd_CnrLt_Stnd_DashFinish", COVERSIDE_LEFT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 160
    { "Bnd_CnrLt_Crch_DashFinish", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 161
    { "Bnd_CnrRt_Stnd_DashFin2Aim", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 162
    { "Bnd_CnrRt_Crch_DashFin2Aim", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 163
    { "Bnd_CnrLt_Stnd_DashFin2Aim", COVERSIDE_LEFT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 164
    { "Bnd_CnrLt_Crch_DashFin2Aim", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 165
    { "Bnd_Cnr_MPGrndThrw_Crch", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 15, { "NONE", "NONE", "NONE", "NONE", "NONE" } }, // 166
    { "Bnd_Cnr_MPGrndThrw_Crch_Lt", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 15, { "NONE", "NONE", "NONE", "NONE", "NONE" } }, // 167
    { "Bnd_Cnr_MPGrndThrw_Crch_Rt", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 15, { "NONE", "NONE", "NONE", "NONE", "NONE" } }, // 168
    { "Bnd_Cnr_MPGrndThrw_Stnd", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 15, { "NONE", "NONE", "NONE", "NONE", "NONE" } }, // 169
    { "Bnd_Cnr_MPGrndThrw_Stnd_Lt", COVERSIDE_RIGHT, COVERSTANCE_STAND, 15, { "NONE", "NONE", "NONE", "NONE", "NONE" } }, // 170
    { "Bnd_Cnr_MPGrndThrw_Stnd_Rt", COVERSIDE_LEFT, COVERSTANCE_STAND, 15, { "NONE", "NONE", "NONE", "NONE", "NONE" } }, // 171
    { "Bnd_CnrLt_Stnd_Peek_Grenade_Throw", COVERSIDE_LEFT, COVERSTANCE_STAND, 15, { "P99", "P99", "P99", "P99", "P99" } }, // 172
    { "Bnd_CnrLt_Crch_Peek_Grenade_Throw", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 15, { "P99", "P99", "P99", "P99", "P99" } }, // 173
    { "Bnd_CnrRt_Stnd_Peek_Grenade_Throw", COVERSIDE_RIGHT, COVERSTANCE_STAND, 15, { "P99", "P99", "P99", "P99", "P99" } }, // 174
    { "Bnd_CnrRt_Crch_Peek_Grenade_Throw", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 15, { "P99", "P99", "P99", "P99", "P99" } }, // 175
    { "Bnd_CnrMid_Stnd_Reload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "UN", "FG", "RFL", "BFG" } }, // 176
    { "Bnd_CnrMid_Crch_Reload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "UN", "FG", "RFL", "BFG" } }, // 177
};

// jb_mp_s: 0x10564460. By Cover_GetReloadAnim.
static constexpr CoverAnimInfo coverReloadAnims[] = {
    { "INVALID", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 0
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_LEFT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 1
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_LEFT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 2
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_LEFT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 3
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_LEFT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 4
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_LEFT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 5
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_LEFT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 6
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_LEFT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 7
    { "Bnd_CnrLt_Stnd_PeekReload", COVERSIDE_LEFT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 8
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_LEFT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 9
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_LEFT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 10
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_LEFT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 11
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_LEFT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 12
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_LEFT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 13
    { "Bnd_CnrLt_Crch_IdlReload", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 14
    { "Bnd_CnrLt_Crch_IdlReload", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 15
    { "Bnd_CnrLt_Crch_IdlReload", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 16
    { "Bnd_CnrLt_Crch_IdlReload", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 17
    { "Bnd_CnrLt_Crch_IdlReload", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 18
    { "Bnd_CnrLt_Crch_IdlReload", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 19
    { "Bnd_CnrLt_Crch_IdlReload", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 20
    { "Bnd_CnrLt_Crch_PeekReload", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 21
    { "Bnd_CnrLt_Crch_IdlReload", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 22
    { "Bnd_CnrLt_Crch_IdlReload", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 23
    { "Bnd_CnrLt_Crch_IdlReload", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 24
    { "Bnd_CnrLt_Crch_IdlReload", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 25
    { "Bnd_CnrLt_Crch_IdlReload", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 26
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 27
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 28
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 29
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 30
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 31
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 32
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 33
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 34
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 35
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 36
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 37
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 38
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 39
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 40
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 41
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 42
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 43
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 44
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 45
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 46
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 47
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 48
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 49
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 50
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 51
    { "Bnd_CnrLt_Stnd_IdlReload", COVERSIDE_MIDDLE, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 52
    { "Bnd_CnrRt_Stnd_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 53
    { "Bnd_CnrRt_Stnd_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 54
    { "Bnd_CnrRt_Stnd_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 55
    { "Bnd_CnrRt_Stnd_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 56
    { "Bnd_CnrRt_Stnd_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 57
    { "Bnd_CnrRt_Stnd_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 58
    { "Bnd_CnrRt_Stnd_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 59
    { "Bnd_CnrRt_Stnd_PeekReload", COVERSIDE_RIGHT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 60
    { "Bnd_CnrRt_Stnd_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 61
    { "Bnd_CnrRt_Stnd_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 62
    { "Bnd_CnrRt_Stnd_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 63
    { "Bnd_CnrRt_Stnd_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 64
    { "Bnd_CnrRt_Stnd_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_STAND, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 65
    { "Bnd_CnrRt_Crch_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 66
    { "Bnd_CnrRt_Crch_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 67
    { "Bnd_CnrRt_Crch_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 68
    { "Bnd_CnrRt_Crch_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 69
    { "Bnd_CnrRt_Crch_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 70
    { "Bnd_CnrRt_Crch_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 71
    { "Bnd_CnrRt_Crch_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 72
    { "Bnd_CnrRt_Crch_PeekReload", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 73
    { "Bnd_CnrRt_Crch_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 74
    { "Bnd_CnrRt_Crch_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 75
    { "Bnd_CnrRt_Crch_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 76
    { "Bnd_CnrRt_Crch_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 77
    { "Bnd_CnrRt_Crch_IdlReload", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 13, { "P99", "P99", "FG", "RFL", "FG" } }, // 78
};

// jb_mp_s: 0x10564F80. By Cover_GetWeaponSwitchAnim.
static constexpr CoverAnimInfo coverWeaponSwitchAnims[] = {
    { "INVALID", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 0
    { "Bnd_CnrLt_Stnd_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 1
    { "Bnd_CnrLt_Stnd_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 2
    { "Bnd_CnrLt_Stnd_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 3
    { "Bnd_CnrLt_Stnd_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 4
    { "Bnd_CnrLt_Stnd_Jog_Holstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 5
    { "Bnd_CnrLt_Stnd_AimMid_Holstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 6
    { "Bnd_CnrLt_Stnd_AimMid_Holstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 7
    { "Bnd_CnrLt_Stnd_Peek_Holstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 8
    { "Bnd_CnrLt_Stnd_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 9
    { "Bnd_CnrLt_Stnd_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 10
    { "Bnd_CnrLt_Stnd_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 11
    { "Bnd_CnrLt_Stnd_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 12
    { "Bnd_CnrLt_Stnd_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 13
    { "Bnd_CnrLt_Crch_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 14
    { "Bnd_CnrLt_Crch_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 15
    { "Bnd_CnrLt_Crch_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 16
    { "Bnd_CnrLt_Crch_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 17
    { "Bnd_CnrLt_Crch_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 18
    { "Bnd_CnrLt_Crch_AimMid_Holstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 19
    { "Bnd_CnrLt_Crch_AimMid_Holstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 20
    { "Bnd_CnrLt_Crch_PeekIdl_Holstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 21
    { "Bnd_CnrLt_Crch_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 22
    { "Bnd_CnrLt_Crch_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 23
    { "Bnd_CnrLt_Crch_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 24
    { "Bnd_CnrLt_Crch_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 25
    { "Bnd_CnrLt_Crch_Idl_Holstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 26
    { "Bnd_CnrRt_Stnd_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 27
    { "Bnd_CnrRt_Stnd_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 28
    { "Bnd_CnrRt_Stnd_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 29
    { "Bnd_CnrRt_Stnd_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 30
    { "Bnd_CnrRt_Stnd_Jog_Holstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 31
    { "Bnd_CnrRt_Stnd_AimMid_Holstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 32
    { "Bnd_CnrRt_Stnd_AimMid_Holstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 33
    { "Bnd_CnrRt_Stnd_Peek_Holstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 34
    { "Bnd_CnrRt_Stnd_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 35
    { "Bnd_CnrRt_Stnd_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 36
    { "Bnd_CnrRt_Stnd_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 37
    { "Bnd_CnrRt_Stnd_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 38
    { "Bnd_CnrRt_Stnd_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 39
    { "Bnd_CnrRt_Crch_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 40
    { "Bnd_CnrRt_Crch_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 41
    { "Bnd_CnrRt_Crch_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 42
    { "Bnd_CnrRt_Crch_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 43
    { "Bnd_CnrRt_Crch_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 44
    { "Bnd_CnrRt_Crch_AimMid_Holstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 45
    { "Bnd_CnrRt_Crch_AimMid_Holstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 46
    { "Bnd_CnrRt_Crch_PeekIdl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 47
    { "Bnd_CnrRt_Crch_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 48
    { "Bnd_CnrRt_Crch_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 49
    { "Bnd_CnrRt_Crch_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 50
    { "Bnd_CnrRt_Crch_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 51
    { "Bnd_CnrRt_Crch_Idl_Holstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 18, { "P99", "P99", "FG", "RFL", "BFG" } }, // 52
    { "Bnd_CnrLt_Stnd_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 53
    { "Bnd_CnrLt_Stnd_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 54
    { "Bnd_CnrLt_Stnd_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 55
    { "Bnd_CnrLt_Stnd_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 56
    { "Bnd_CnrLt_Stnd_Jog_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 57
    { "Bnd_CnrLt_Stnd_AimMid_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 58
    { "Bnd_CnrLt_Stnd_AimMid_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 59
    { "Bnd_CnrLt_Stnd_Peek_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 60
    { "Bnd_CnrLt_Stnd_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 61
    { "Bnd_CnrLt_Stnd_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 62
    { "Bnd_CnrLt_Stnd_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 63
    { "Bnd_CnrLt_Stnd_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 64
    { "Bnd_CnrLt_Stnd_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 65
    { "Bnd_CnrLt_Crch_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 66
    { "Bnd_CnrLt_Crch_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 67
    { "Bnd_CnrLt_Crch_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 68
    { "Bnd_CnrLt_Crch_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 69
    { "Bnd_CnrLt_Crch_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 70
    { "Bnd_CnrLt_Crch_AimMid_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 71
    { "Bnd_CnrLt_Crch_AimMid_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 72
    { "Bnd_CnrLt_Crch_PeekIdl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 73
    { "Bnd_CnrLt_Crch_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 74
    { "Bnd_CnrLt_Crch_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 75
    { "Bnd_CnrLt_Crch_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 76
    { "Bnd_CnrLt_Crch_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 77
    { "Bnd_CnrLt_Crch_Idl_UnHolstr", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 78
    { "Bnd_CnrRt_Stnd_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 79
    { "Bnd_CnrRt_Stnd_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 80
    { "Bnd_CnrRt_Stnd_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 81
    { "Bnd_CnrRt_Stnd_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 82
    { "Bnd_CnrRt_Stnd_Jog_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 83
    { "Bnd_CnrRt_Stnd_AimMid_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 84
    { "Bnd_CnrRt_Stnd_AimMid_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 85
    { "Bnd_CnrRt_Stnd_Peek_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 86
    { "Bnd_CnrRt_Stnd_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 87
    { "Bnd_CnrRt_Stnd_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 88
    { "Bnd_CnrRt_Stnd_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 89
    { "Bnd_CnrRt_Stnd_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 90
    { "Bnd_CnrRt_Stnd_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_STAND, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 91
    { "Bnd_CnrRt_Crch_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 92
    { "Bnd_CnrRt_Crch_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 93
    { "Bnd_CnrRt_Crch_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 94
    { "Bnd_CnrRt_Crch_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 95
    { "Bnd_CnrRt_Crch_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 96
    { "Bnd_CnrRt_Crch_AimMid_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 97
    { "Bnd_CnrRt_Crch_AimMid_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 98
    { "Bnd_CnrRt_Crch_PeekIdl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 99
    { "Bnd_CnrRt_Crch_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 100
    { "Bnd_CnrRt_Crch_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 101
    { "Bnd_CnrRt_Crch_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 102
    { "Bnd_CnrRt_Crch_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 103
    { "Bnd_CnrRt_Crch_Idl_UnHolstr", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 19, { "P99", "P99", "FG", "RFL", "BFG" } }, // 104
};

// jb_mp_s: 0x10565E48. By Cover_GetGrenadeAnim.
static constexpr CoverAnimInfo coverGrenadeAnims[] = {
    { "INVALID", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 0
    { "Bnd_CnrLt_Stnd_Grenade_Throw", COVERSIDE_LEFT, COVERSTANCE_STAND, 15, { "P99", "P99", "P99", "P99", "P99" } }, // 1
    { "Bnd_CnrRt_Stnd_Grenade_Throw", COVERSIDE_RIGHT, COVERSTANCE_STAND, 15, { "P99", "P99", "P99", "P99", "P99" } }, // 2
    { "Bnd_CnrLt_Crch_Grenade_Throw", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 15, { "P99", "P99", "P99", "P99", "P99" } }, // 3
    { "Bnd_CnrRt_Crch_Grenade_Throw", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 15, { "P99", "P99", "P99", "P99", "P99" } }, // 4
    { "Bnd_CnrLt_LwCvr_Grenade_Throw", COVERSIDE_LEFT, COVERSTANCE_LOW, 15, { "P99", "P99", "P99", "P99", "P99" } }, // 5
    { "Bnd_CnrRt_LwCvr_Grenade_Throw", COVERSIDE_RIGHT, COVERSTANCE_LOW, 15, { "P99", "P99", "P99", "P99", "P99" } }, // 6
};

// jb_mp_s: 0x10565F48. By Cover_GetFireAnim.
static constexpr CoverAnimInfo coverFireAnims[] = {
    { "INVALID", COVERSIDE_RIGHT, COVERSTANCE_STAND, 1, { "P99", "UN", "FG", "RFL", "BFG" } }, // 0
    { "Bnd_CnrLt_Stnd_FireMidPartial", COVERSIDE_LEFT, COVERSTANCE_STAND, 12, { "P99", "P99", "FG", "RFL", "BFG" } }, // 1
    { "Bnd_CnrRt_Stnd_FireMidPartial", COVERSIDE_RIGHT, COVERSTANCE_STAND, 12, { "P99", "P99", "FG", "RFL", "BFG" } }, // 2
    { "Bnd_CnrLt_Crch_FireMidPartial", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 12, { "P99", "P99", "FG", "RFL", "BFG" } }, // 3
    { "Bnd_CnrRt_Crch_FireMidPartial", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 12, { "P99", "P99", "FG", "RFL", "BFG" } }, // 4
    { "Bnd_CnrLt_LwCvr_BlndFire", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 12, { "P99", "P99", "FG", "RFL", "BFG" } }, // 5
    { "Bnd_CnrRt_LwCvr_BlndFire", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 12, { "P99", "P99", "FG", "RFL", "BFG" } }, // 6
    { "Bnd_CnrLt_LwCvr_FireMidPartial", COVERSIDE_LEFT, COVERSTANCE_CROUCH, 12, { "P99", "P99", "FG", "RFL", "BFG" } }, // 7
    { "Bnd_CnrRt_LwCvr_FireMidPartial", COVERSIDE_RIGHT, COVERSTANCE_CROUCH, 12, { "P99", "P99", "FG", "RFL", "BFG" } }, // 8
};

// Which ending a weapon has in the names of the reload animations: { ending, start of the weapon name }. The first that fits.
// jb_mp_s: 0x105560C8
static constexpr const char *coverReloadWeapons[][2] = {
    { "_SAF45", "SAF45" },
    { "_SAF9", "SAF9" },
    { "_SAF9", "mp5" },
    { "_SAF9", "gold_mp5" },
    { "_A3Raker", "A3Raker" },
    { "_A3Raker", "aug" },
    { "_A3Raker", "vkp08" },
    { "_HutchA3", "HutchinsonA3" },
    { "_HutchA3", "s1300_pump_mp" },
    { "_HutchA3", "gold_s1300_pump_mp" },
    { "_p99", "p99" },
    { "_p99", "gold_p99" },
    { "_p99", "nailgun" },
    { "_1911", "1911" },
    { "_1911", "colt1911" },
    { "_1911", "gold_colt1911" },
    { "_Mk3LLD", "Mk3LLD" },
    { "_Mk3LLD", "scar" },
    { "_TND16", "TND16" },
    { "_TND16", "m4" },
    { "_WA2000", "WA2000" },
    { "_WA2000", "gold_WA2000" },
    { "_M14", "M14" },
    { "_LTKSM", "LTKSM" },
    { "_LTKSM", "sw500" },
    { "_LTKSM", "magnum" },
    { "_LTKSM", "golden_gun" },
    { "_VTAK31", "VTAK31" },
    { "_VTAK31", "svd_dragunov" },
    { "_LTD22", "LTD22" },
    { "_LTD22", "calico" },
    { "_LTD22", "gold_calico" },
    { "_Mantis", "Mantis" },
    { "_Mantis", "mac11" },
    { "_Mantis", "gold_mac11" },
    { "_GF17", "GF18a" },
    { "_GF17", "GF17" },
    { "_GF17", "glock" },
    { "_GF17", "gold_glock" },
    { "_DAD", "DAD" },
    { "_DAD", "m32" },
    { "_HutchinsonA4", "HutchinsonA4" },
    { "_HutchinsonA4", "s1300_auto_mp" },
    { "_8CAT", "8CAT" },
    { "_8CAT", "m60e3" },
    { "_8CAT", "gold_m60e3" },
    { "_FRWL", "FRWL" },
    { "_FRWL", "aksu" },
    { "_FRWL", "gold_aksu" },
};

// Numbers of coverAnims that the code names.
enum : int32_t
{
    COVERANIM_NONE = 0,
    COVERANIM_COPLANAR_IN = 11, // the left one follows
    COVERANIM_COPLANAR_DOOR_IN = 15,
    COVERANIM_SLIDE_IN = 17, // right, right from the right, right from the left, then the same for left
    COVERANIM_SLIDE_IN_LEFT = 20,
    COVERANIM_SLIDE_STOP = 35,
    COVERANIM_END_OF_SLIDES = 53,
    COVERANIM_IDLE_RIGHT_STAND = 56,
    COVERANIM_IDLE_RIGHT_CROUCH = 60,
    COVERANIM_WALK_RIGHT = 64, // stand, crouch, back stand, back crouch
    COVERANIM_IDLE_LEFT_STAND = 68,
    COVERANIM_IDLE_LEFT_CROUCH = 72,
    COVERANIM_WALK_LEFT = 76,
    COVERANIM_AIM_IDLE_RIGHT = 80, // stand, crouch, and with the weapon pulled back
    COVERANIM_AIM_WALK_RIGHT = 84,
    COVERANIM_AIM_IDLE_LEFT = 92,
    COVERANIM_AIM_WALK_LEFT = 96,
    COVERANIM_PEEK_RIGHT_STAND = 104,
    COVERANIM_PEEK_RIGHT_CROUCH = 108,
    COVERANIM_PEEK_LEFT_STAND = 112,
    COVERANIM_PEEK_LEFT_CROUCH = 116,
    COVERANIM_AIM_RIGHT_STAND = 120,
    COVERANIM_AIM_RIGHT_CROUCH = 122,
    COVERANIM_AIM_LEFT_STAND = 124,
    COVERANIM_AIM_LEFT_CROUCH = 126,
    COVERANIM_BLIND_AIM = 128, // right stand, right crouch, left stand, left crouch
    COVERANIM_FIRE = 132,
    COVERANIM_BLIND_FIRE = 136,
    COVERANIM_LOW_BLIND_FIRE = 140, // right, left
    COVERANIM_LOW_AIM = 142,
    COVERANIM_LOW_BLIND_AIM = 147,
    COVERANIM_LOW_BLIND_TO_IDLE = 149,
    COVERANIM_IDLE_TO_LOW_BLIND = 150,
    COVERANIM_LOW_STRAFE = 151, // to the right, to the left; then the same while aiming left
    COVERANIM_DASH = 157,
    COVERANIM_PEEK_GRENADE = 172, // left stand, left crouch, right stand, right crouch
};

// By the entity state: 0 for left, 1 for right. jb_mp_s: 0x10556250
static constexpr int32_t coverEnterAnims[8][2] = {
    { 4, 3 },  // into a peek: crouch
    { 6, 5 },  // crouch, and entered ducked
    { 2, 1 },  // stand
    { 10, 9 }, // to the wall: crouch, looks away from it
    { 10, 9 }, { 10, 9 },
    { 8, 7 }, // stand
    { 8, 7 },
};

// jb_mp_s: 0x104B3160
static constexpr const char *coverFaceAnims[] = { "Bnd_Cnr_Facial", "Bnd_Cnr_Reload_Facial",
    "Bnd_Cnr_BlindFire_Facial", "Bnd_CnrLt_Stnd_Idl_A_Facial", "Bnd_CnrLt_Stnd_Idl_B_Facial",
    "Bnd_CnrLt_Crch_Idl_A_Facial", "Bnd_CnrLt_Crch_Idl_B_Facial", "Bnd_CnrRt_Stnd_Idl_A_Facial",
    "Bnd_CnrRt_Stnd_Idl_B_Facial", "Bnd_CnrRt_Crch_Idl_A_Facial", "Bnd_CnrRt_Crch_Idl_B_Facial" };
constexpr int32_t COVERFACE_RELOAD = 1;
constexpr int32_t COVERFACE_BLIND_FIRE = 2;
constexpr int32_t COVERFACE_FIRST_FIDGET = 3; // from here on in step with the body

// { animation of the body, face }. jb_mp_s: 0x104B3190
static constexpr int32_t coverFacesOfAnims[][2] = { { 68, 0 }, { 69, 3 }, { 70, 4 }, { 72, 0 }, { 73, 5 }, { 74, 6 },
    { 56, 0 }, { 57, 7 }, { 58, 8 }, { 60, 0 }, { 61, 9 }, { 62, 10 }, { 112, 0 }, { 113, 3 }, { 114, 4 }, { 116, 0 },
    { 117, 5 }, { 118, 6 }, { 119, 6 }, { 104, 0 }, { 105, 7 }, { 106, 8 }, { 108, 0 }, { 109, 9 }, { 110, 10 },
    { 111, 10 } };

// ---- what plays now ----

struct CoverAnimLayer // my name
{
    Player::AnimHandle handle;
    int32_t anim = 0; // the number in the table of the layer; 0 for none
};

// 72 bytes in the DLL. A layer named "weapon" moves the weapon itself. My names.
struct CoverAnimData
{
    CoverAnimLayer body;         // coverAnims, priority 0
    CoverAnimLayer bodyWeapon;   // priority 1
    CoverAnimLayer reload;       // coverReloadAnims, 2
    CoverAnimLayer reloadWeapon; // 3
    CoverAnimLayer weaponSwitch; // coverWeaponSwitchAnims, 4
    CoverAnimLayer grenade;      // coverGrenadeAnims, 5
    CoverAnimLayer fire;         // coverFireAnims, 6
    CoverAnimLayer fireWeapon;   // 7
    CoverAnimLayer face;         // one more than the number in coverFaceAnims, 8
};

constexpr float BLEND_AUTO = -1.0f; // the default of a duration or speed

// jb_mp_s: 0x101FD0D0, 0x101FD110
void Cover_FreeAnimData(coverBGInfo_t *info)
{
    if (!info->animData)
        return;
    delete info->animData;
    info->animData = nullptr;
    info->flags |= 4;
}

// jb_mp_s: 0x101E8AD0
void Cover_ExitAnimData(const playerState_t *ps)
{
    Cover_FreeAnimData(Cover_GetBGInfo(ps));
}

// jb_mp_s: 0x101E8B30
void Cover_InitAnimData(const playerState_t *ps)
{
    coverBGInfo_t *const info = Cover_GetBGInfo(ps);
    delete info->animData;
    info->animData = new CoverAnimData;
    info->flags = 4;
    info->fidgetInterval = 0;
    info->fidgetVariant = 0;
    info->reloadAnimFrac = 0.0f;
}

// ---- the state of the player, from the entity ----

struct CoverAnimState // what the functions here pass on; my name
{
    const entityState_t *es;
    const LerpEntityStatePlayer *player;
    uint32_t flags;      // coverState.flags
    uint32_t layerFlags; // coverState.layerFlags
    bool ducking;
    bool right; // faces right
    const WeaponDef *weapDef;
    coverBGInfo_t *info;
    CoverAnimData *data;
    Player::AnimationPlayer *animPlayer;
    int32_t msec;
};

static int32_t WeaponType(const WeaponDef *weapDef, int32_t weapon)
{
    if (!weapon)
        return COVERWEAPON_UNARMED;
    switch (weapDef->weapClass)
    {
    case WEAPCLASS_SMG:
    case WEAPCLASS_SPREAD:
        return COVERWEAPON_FOREGRIP;
    case WEAPCLASS_ROCKETLAUNCHER:
    case WEAPCLASS_MG:
        return COVERWEAPON_BIG_FOREGRIP;
    case WEAPCLASS_RIFLE:
        return COVERWEAPON_RIFLE;
    default:
        return COVERWEAPON_PISTOL;
    }
}

// jb_mp_s: 0x101E77A0
static std::string Cover_GetAnimNameFromBank(const CoverAnimState &state, const CoverAnimInfo *bank, int32_t anim)
{
    const CoverAnimInfo &info = bank[anim];
    if (std::strstr(info.name, "Grnd"))
        return info.name;
    int32_t type = WeaponType(state.weapDef, state.es->weapon);
    if (type == COVERWEAPON_RIFLE)
    {
        // Only blind shots have their own animations for a rifle. The DLL asks this for the other banks too
        const bool blindFire =
            (anim >= 136 && anim <= 141) || (anim >= 128 && anim <= 131) || (anim >= 146 && anim <= 148);
        type = blindFire ? COVERWEAPON_RIFLE : COVERWEAPON_FOREGRIP;
    }
    return std::string(info.name) + "_" + info.weapon[type];
}

// The animation of the weapon has the name of that of the body, with another start.
static std::string Cover_GetWeaponAnimName(std::string name) // my name
{
    return name.replace(0, 3, "Wep");
}

static bool StartsWith(const char *name, const char *start)
{
    return !_strnicmp(name, start, std::strlen(start));
}

// One weapon has a pump to move after a shot. jb_mp_s: 0x101E7A00
static const char *Cover_GetPumpWeapon(const CoverAnimState &state) // my name; null for the other weapons
{
    return state.weapDef && StartsWith(state.weapDef->szInternalName, "HutchinsonA3") ? "_HutchA3" : nullptr;
}

static bool IsFireAnim(int32_t anim)
{
    return anim >= COVERANIM_FIRE && anim < COVERANIM_LOW_BLIND_FIRE;
}

// jb_mp_s: 0x101E7E20
static std::string Cover_GetBodyAnimName(const CoverAnimState &state, int32_t anim) // my name
{
    std::string name = Cover_GetAnimNameFromBank(state, coverAnims, anim);
    const char *const pump = IsFireAnim(anim) ? Cover_GetPumpWeapon(state) : nullptr;
    return pump ? name + pump : name;
}

// *hasWeapon: there is one for the weapon too. jb_mp_s: 0x101E7B70, 0x101E7A90, 0x101E7460
static std::string Cover_GetReloadAnimName(const CoverAnimState &state, int32_t anim, bool *hasWeapon) // my name
{
    std::string name = Cover_GetAnimNameFromBank(state, coverReloadAnims, anim);
    *hasWeapon = false;
    if (!state.weapDef)
        return name;
    for (const auto &weapon : coverReloadWeapons)
    {
        if (!StartsWith(state.weapDef->szInternalName, weapon[1]))
            continue;
        name += weapon[0];
        if (state.weapDef->bSegmentedReload)
        {
            if ((state.layerFlags & COVER_LAYER_RELOADING) != 0)
                name += "_cycle";
            else if ((state.layerFlags & COVER_LAYER_RELOAD_START) != 0)
                name += "_start";
            else
                name += "_end";
        }
        *hasWeapon = true;
        break;
    }
    return name;
}

// The position in one group of 13 of the reload and weapon switch animations. jb_mp_s: 0x101E7960
static int32_t Cover_GetPoseIndex(const CoverAnimState &state) // my name
{
    const bool moves = state.player->walkAnimFrac != 0.0f;
    if ((state.flags & COVER_MODE_ENTER_COVER) != 0)
        return 0;
    if ((state.flags & COVER_MODE_EXIT_COVER) != 0)
        return 1;
    if ((state.flags & COVER_MODE_MOVE) != 0)
        return moves ? 3 : 2;
    if ((state.flags & COVER_MODE_MOVE_AIM) != 0)
        return moves ? 6 : 5;
    if ((state.flags & COVER_MODE_PEEK) != 0)
        return 7;
    if ((state.flags & COVER_AIM_MODES) != 0)
        return 8;
    if ((state.flags & COVER_MODE_CORNER_TRANS) != 0)
        return 9;
    return (state.flags & (COVER_MODE_DASH | COVER_MODE_DASH_FINISH)) != 0 ? 10 : 2;
}

// jb_mp_s: 0x101E7C60
static int32_t Cover_GetWeaponSwitchAnim(const CoverAnimState &state) // my name
{
    const bool raising = (state.layerFlags & COVER_LAYER_DROPPING) == 0;
    return 13 * (state.ducking + 2 * (state.right + 2 * raising)) + Cover_GetPoseIndex(state) + 1;
}

// jb_mp_s: 0x101E7CB0
static int32_t Cover_GetReloadAnim(const CoverAnimState &state) // my name
{
    return 13 * ((state.right ? 4 : 0) + state.ducking) + Cover_GetPoseIndex(state) + 1;
}

// jb_mp_s: 0x101E75C0
static int32_t Cover_GetGrenadeAnim(const CoverAnimState &state) // my name
{
    if (!state.ducking)
        return state.right + 1;
    return state.right + 2 * (((state.flags & COVER_MUST_DUCK) != 0) + 1) + 1;
}

// jb_mp_s: 0x101E7570
static int32_t Cover_GetFireAnim(const CoverAnimState &state) // my name
{
    int32_t stance = state.ducking;
    if ((state.flags & COVER_MODE_AIM_LOW_COVER) != 0)
        stance = (state.flags & COVER_BLIND_FIRE) != 0 ? 2 : 3;
    return state.right + 2 * stance + 1;
}

// jb_mp_s: 0x101E6EF0
static int32_t Cover_GetFaceAnim(const CoverAnimState &state) // my name
{
    if ((state.flags & COVER_BLIND_FIRE) != 0 && (state.flags & COVER_ATTACKING) != 0)
        return COVERFACE_BLIND_FIRE;
    if ((state.flags & COVER_MODE_PEEK) == 0 &&
        ((state.flags & COVER_MODE_MOVE) == 0 || state.player->walkAnimFrac > 0.0f))
        return 0;
    for (const auto &entry : coverFacesOfAnims)
    {
        if (entry[0] == state.data->body.anim)
            return entry[1];
    }
    return 0;
}

// ---- times ----

static bool IsSw500(const WeaponDef *weapDef)
{
    return !_stricmp(BG_GetPlayerAnimTypeName(weapDef->playerAnimType), "sw500");
}

constexpr int32_t IMPACT_TYPE_SHOTGUN = 4; // my name

// jb_mp_s: 0x101E7D60
static float Cover_GetFireAnimTimeScale(const WeaponDef *weapDef) // my name
{
    if (weapDef->impactType == IMPACT_TYPE_SHOTGUN)
        return bgv.cover_shotgun_fire_anim_speed_scaler.value;
    return IsSw500(weapDef) ? 0.3f : 1.0f;
}

// jb_mp_s: 0x101E7DB0
float Cover_GetFireTimeScale(const playerState_t *ps, const WeaponDef *weapDef)
{
    if (!IsInCover(ps))
        return 1.0f;
    if (weapDef->impactType != IMPACT_TYPE_SHOTGUN)
        return IsSw500(weapDef) ? 0.3f : 1.0f;
    return (ps->coverState.flags & (COVER_MODE_MOVE_AIM | COVER_MODE_AIM_LOW_COVER)) != 0
        ? bgv.cover_shotgun_fire_partial_anim_speed_scaler.value
        : bgv.cover_shotgun_fire_anim_speed_scaler.value;
}

// In seconds: holding it back and the throw. jb_mp_s: 0x101E7FC0
static float Cover_GetGrenadeAnimTime(const CoverAnimState &state) // my name
{
    const WeaponDef *const weapDef = BG_GetWeaponDef(state.es->un3.player.offHandIndex);
    const float fireTime = (float)((double)weapDef->iFireTime * Cover_GetFireAnimTimeScale(weapDef));
    return (float)((float)((double)fireTime + weapDef->iHoldFireTime) * 0.001000000047497451);
}

// The time of one run in seconds, below 0 for none.
static float Cover_GetAnimLength(const std::string &name) // my name
{
    const XAnimParts *const parts = XAnimFindData(name.c_str());
    if (!parts)
        return -1.0f;
    return (float)(1.0 / (parts->numframes ? parts->frequency : parts->framerate));
}

// jb_mp_s: 0x101E7600
static float Cover_GetLocomotionSpeed(const CoverAnimState &state) // my name
{
    const float speed = std::fabs(state.player->walkAnimFrac);
    if ((state.flags & COVER_MODE_MOVE_AIM) != 0)
        return speed * (state.ducking ? bgv.cover_aim_walk_anim_speed_fac_crch.value
                                      : bgv.cover_aim_walk_anim_speed_fac_stnd.value);
    // The DLL can also ask for a jog here, but never does
    const float max = state.ducking ? 70.0f : 120.0f;
    return (speed <= max ? speed : max) *
        (state.ducking ? bgv.cover_walk_anim_speed_fac_crch.value : bgv.cover_walk_anim_speed_fac_stnd.value);
}

// How fast the animation must run to keep up with the player. jb_mp_s: 0x101E8380
static float Cover_CalcAnimSpeed(CoverAnimState &state, int32_t anim) // my name
{
    coverBGInfo_t *const info = state.info;
    const float frac = state.player->walkAnimFrac;
    float speed = 1.0f;
    if (bgv.cover_new_locomotion.enabled && (state.flags & (COVER_MODE_MOVE | COVER_MODE_MOVE_AIM)) != 0)
    {
        speed = Cover_GetLocomotionSpeed(state);
    }
    else
    {
        float length = 0.0f;
        if (state.data->body.anim != anim)
            length = Cover_GetAnimLength(Cover_GetBodyAnimName(state, anim));
        else if (state.data->body.handle.IsActive())
            length = state.data->body.handle.GetDuration();
        const float frametime = (float)(state.msec * 0.001000000047497451);
        if (length > 0.0f && frametime > 0.0f)
        {
            if ((frac < 0.0f && info->lastWalkAnimFrac > 0.0f) || (frac > 0.0f && info->lastWalkAnimFrac < 0.0f))
                info->lastWalkAnimFrac = 0.0f;
            float step = std::fabs(frac) - std::fabs(info->lastWalkAnimFrac);
            if (step < 0.0f)
                step += 1.0f;
            speed = (float)((double)step * length / frametime);
        }
    }
    info->lastWalkAnimFrac = frac;
    return speed;
}

// How long the animation takes, seconds. The default if nothing is special. jb_mp_s: 0x101E7020
static float Cover_GetSpecialDuration(int32_t anim, int32_t oldAnim, float duration)
{
    const CoverAnimInfo &now = coverAnims[anim];
    const CoverAnimInfo &old = coverAnims[oldAnim];
    if (now.action == COVERACTION_DASH)
        return duration;
    const bool turns = (old.side == COVERSIDE_RIGHT && now.side == COVERSIDE_LEFT) ||
        (old.side == COVERSIDE_LEFT && now.side == COVERSIDE_RIGHT);
    if (now.stance == COVERSTANCE_CROUCH && turns &&
        (now.action == COVERACTION_WALK || (now.action == COVERACTION_16 && old.action == COVERACTION_WALK)))
        duration = bgv.cover_anim_dur_crch_r_to_l_walk.value;
    if ((old.action == COVERACTION_PEEK || old.action == COVERACTION_AIM) && now.action == COVERACTION_17)
        return bgv.cover_anim_dur_peek_to_aim.value;
    return duration;
}

static bool IsMoveAction(int32_t action)
{
    return action == COVERACTION_IDLE || action == COVERACTION_WALK || action == COVERACTION_MOVE_AIM ||
        action == COVERACTION_MOVE_AIM_WALK;
}

// How long the animation fades in, seconds. Later rules win. jb_mp_s: 0x101E70D0
static float Cover_GetSpecialFadeInTime(int32_t anim, int32_t oldAnim, float fadeTime)
{
    const CoverAnimInfo &now = coverAnims[anim];
    const CoverAnimInfo &old = coverAnims[oldAnim];
    const bool crouch = now.stance == COVERSTANCE_CROUCH;
    if (now.action == COVERACTION_DASH)
        return fadeTime;

    if (bgv.cover_new_locomotion.enabled &&
        ((old.action == COVERACTION_WALK && (now.action == COVERACTION_WALK || now.action == COVERACTION_IDLE)) ||
            (old.action == COVERACTION_IDLE && now.action == COVERACTION_WALK)))
        fadeTime = bgv.cover_anim_fade_time_loco_idle_to_walk.value;

    if ((old.side == COVERSIDE_MIDDLE) != (now.side == COVERSIDE_MIDDLE))
        fadeTime = crouch ? bgv.cover_anim_fade_time_mid_to_lr_crch.value
                          : bgv.cover_anim_fade_time_mid_to_lr_stnd.value;

    if (now.side != old.side && now.side != COVERSIDE_MIDDLE && old.side != COVERSIDE_MIDDLE)
    {
        const bool walks = now.action == COVERACTION_WALK ||
            (now.action == COVERACTION_16 && old.action == COVERACTION_WALK);
        const bool stands = now.action == COVERACTION_IDLE ||
            (now.action == COVERACTION_16 && old.action == COVERACTION_IDLE);
        if (walks)
            fadeTime = crouch ? bgv.cover_anim_fade_time_r_to_l_walk_crch.value
                              : bgv.cover_anim_fade_time_r_to_l_walk_stnd.value;
        else if (stands)
            fadeTime = crouch ? bgv.cover_anim_fade_time_r_to_l_idle_crch.value
                              : bgv.cover_anim_fade_time_r_to_l_idle_stnd.value;
        else
            fadeTime = 0.0f;
    }
    if (crouch && now.action == COVERACTION_IDLE && old.action == COVERACTION_WALK)
        fadeTime = bgv.cover_anim_fade_time_idle_to_walk_crch.value;
    else if (crouch && now.action == COVERACTION_WALK && old.action == COVERACTION_IDLE)
        fadeTime = bgv.cover_anim_fade_time_walk_to_idle_crch.value;

    const float moveToPeek =
        crouch ? bgv.cover_anim_fade_time_move_to_peek_crch.value : bgv.cover_anim_fade_time_move_to_peek_stnd.value;
    const float peekToBlind = crouch ? bgv.cover_anim_fade_time_peek_to_blind_crch.value
                                     : bgv.cover_anim_fade_time_peek_to_blind_stnd.value;
    if (IsMoveAction(old.action) && now.action == COVERACTION_PEEK)
        fadeTime = moveToPeek;
    if (old.action == COVERACTION_PEEK)
    {
        if (IsMoveAction(now.action))
            fadeTime = moveToPeek;
        if (now.action == COVERACTION_17)
            fadeTime = bgv.cover_anim_fade_time_peek_to_aim_trans.value;
        else if (now.action == COVERACTION_AIM)
            fadeTime = bgv.cover_anim_fade_time_peek_to_aim_old.value;
        else if (now.action == COVERACTION_BLIND_AIM)
            fadeTime = peekToBlind;
    }
    else if (old.action == COVERACTION_17 && now.action == COVERACTION_AIM)
        fadeTime = bgv.cover_anim_fade_time_peek_to_aim.value;
    else if (old.action == COVERACTION_AIM && now.action == COVERACTION_PEEK)
        fadeTime = bgv.cover_anim_fade_time_peek_to_aim_old.value;
    else if (old.action == COVERACTION_BLIND_AIM && now.action == COVERACTION_PEEK)
        fadeTime = peekToBlind;

    if ((old.stance == COVERSTANCE_CROUCH && now.stance == COVERSTANCE_LOW) ||
        (old.stance == COVERSTANCE_LOW && now.stance == COVERSTANCE_CROUCH))
        fadeTime = now.action == COVERACTION_BLIND_AIM ? bgv.cover_anim_fade_time_crch_to_lc_blind.value
                                                       : bgv.cover_anim_fade_time_crch_to_lc_aim.value;
    else if ((old.stance == COVERSTANCE_CROUCH && now.stance == COVERSTANCE_STAND) ||
        (old.stance == COVERSTANCE_STAND && now.stance == COVERSTANCE_CROUCH))
        fadeTime = bgv.cover_anim_fade_time_stance.value;

    if (old.action == COVERACTION_ENTER && (now.action == COVERACTION_IDLE || now.action == COVERACTION_WALK))
        fadeTime = 0.3f;
    if (now.action == COVERACTION_BLIND_AIM && old.action == COVERACTION_FIRE)
        fadeTime = 0.3f;
    return fadeTime;
}

// The curve of the blend, from the dvars cover_blend_*. jb_mp_s: 0x101E80C0
static std::unique_ptr<Player::AnimModifier> Cover_GetSpecialModifier(int32_t anim, int32_t oldAnim)
{
    const CoverAnimInfo &now = coverAnims[anim];
    const CoverAnimInfo &old = coverAnims[oldAnim];
    if (now.action == COVERACTION_DASH)
        return nullptr;
    auto modifier = std::make_unique<Player::CoverAnimModifier>();
    float duration = 0.3f;
    int32_t type = 0;
    int32_t graph = 0;
#define USE_BLEND(name)                                                                                              \
    (duration = bgv.cover_blend_##name##fadetime.value, type = bgv.cover_blend_##name##fadetype.integer,             \
        graph = bgv.cover_blend_##name##fadegraphindex.integer)
    const auto goes = [&](int32_t from, int32_t to) { return old.action == from && now.action == to; };
    if (goes(COVERACTION_IDLE, COVERACTION_IDLE))
        USE_BLEND(moveidle2moveidle);
    else if (goes(COVERACTION_MOVE_AIM, COVERACTION_MOVE_AIM))
        USE_BLEND(moveaimidle2moveaimidle);
    else if (goes(COVERACTION_DASH, COVERACTION_ENTER))
        USE_BLEND(dashentercover);
    if (!oldAnim && now.action == COVERACTION_ENTER)
        USE_BLEND(entercover);
    if (goes(COVERACTION_ENTER, COVERACTION_IDLE))
        USE_BLEND(entercovertoidle);
    else if (goes(COVERACTION_IDLE, COVERACTION_WALK))
        USE_BLEND(idletowalk);
    else if (goes(COVERACTION_WALK, COVERACTION_IDLE))
        USE_BLEND(walktoidle);
    if (now.side != old.side && goes(COVERACTION_WALK, COVERACTION_WALK))
        USE_BLEND(walktowalk);
    if (now.stance != old.stance)
        USE_BLEND(stance);
    if (goes(COVERACTION_PEEK, COVERACTION_AIM))
        USE_BLEND(peektoaim);
    // The DLL has the names of these dvars the other way round too
    else if (goes(COVERACTION_PEEK, COVERACTION_IDLE))
        USE_BLEND(moveidletopeek);
    else if (goes(COVERACTION_IDLE, COVERACTION_AIM))
        USE_BLEND(moveidletoaim);
    else if (goes(COVERACTION_IDLE, COVERACTION_PEEK))
        USE_BLEND(peektomoveidle);
#undef USE_BLEND
    modifier->m_duration = duration;
    modifier->m_type = (Player::CoverAnimModifier::BlendType)type;
    modifier->m_graph = graph;
    return modifier;
}

// ---- the layers ----

static Player::AnimHandle PlayAnim(const CoverAnimState &state, const std::string &name, float priority,
    float fadeTime, float speed, bool syncTime, float startTime,
    std::unique_ptr<Player::AnimModifier> modifier = nullptr)
{
    Player::AnimDesc desc;
    desc.name = name.c_str();
    return state.animPlayer->PlayAnim(desc, priority, fadeTime, speed, true, syncTime, startTime,
        std::move(modifier));
}

// jb_mp_s: 0x101E8880
static void Cover_StopLayer(CoverAnimLayer *layer) // my name
{
    if (!layer->anim)
        return;
    layer->handle.KillAnim();
    *layer = {};
}

static float SpeedForTime(const Player::AnimHandle &handle, int32_t msec)
{
    return (float)((double)handle.GetDuration() / (float)((msec ? msec : 200) * 0.001000000047497451));
}

static const char *Cover_GetModeName(uint32_t flags) // my name; part of the next function
{
    static constexpr struct
    {
        uint32_t flag;
        const char *name;
    } modeNames[] = { { COVER_MODE_ENTER_COVER, "ENTER COVER" }, { COVER_MODE_EXIT_COVER, "EXIT COVER" },
        { COVER_MODE_MOVE, "MOVE" }, { COVER_MODE_MOVE_AIM, "MOVE AIM" }, { COVER_MODE_PEEK, "PEEK" },
        { COVER_MODE_AIM, "AIM" }, { COVER_MODE_AIM_AROUND_CORNER, "AIM AROUND CORNER" },
        { COVER_MODE_AIM_LOW_COVER, "AIM LOW COVER" }, { COVER_MODE_CORNER_TRANS, "CORNER TRANS" },
        { COVER_MODE_DASH_FINISH, "DASH FINISH" } };
    for (const auto &mode : modeNames)
    {
        if ((flags & mode.flag) != 0)
            return mode.name;
    }
    return ""; // what is on the stack, in the DLL
}

// The body. duration and speed may be BLEND_AUTO. sync: a loop goes on where the one before it was.
// jb_mp_s: 0x101E93A0
static void Cover_PlayAnim(CoverAnimState &state, int32_t anim, float fadeTime, float duration, bool force,
    float speed, float startTime, bool sync)
{
    CoverAnimLayer &body = state.data->body;
    coverBGInfo_t *const info = state.info;
    if (!force)
    {
        const bool plays = anim == body.anim && body.handle.IsActive() && !body.handle.HasEnded();
        if (plays || anim == info->nextAnim)
        {
            if (anim == body.anim && speed > -1.0f && body.handle.IsActive())
                body.handle.SetAnimSpeed(speed);
            return;
        }
    }

    info->nextAnim = COVERANIM_NONE;
    const int32_t oldAnim = body.anim;
    const CoverAnimInfo &old = coverAnims[oldAnim];
    bool between = false;
    if (oldAnim && state.weapDef && state.es->weapon &&
        WeaponType(state.weapDef, state.es->weapon) == COVERWEAPON_PISTOL)
    {
        // With a pistol there is an animation for getting up to a blind shot over low cover on the left side
        const CoverAnimInfo &now = coverAnims[anim];
        int32_t transition = COVERANIM_NONE;
        if (now.side == COVERSIDE_LEFT)
        {
            if (oldAnim != COVERANIM_IDLE_TO_LOW_BLIND && old.stance == COVERSTANCE_CROUCH &&
                now.stance == COVERSTANCE_LOW && now.action == COVERACTION_BLIND_AIM)
                transition = COVERANIM_IDLE_TO_LOW_BLIND;
            else if (oldAnim != COVERANIM_LOW_BLIND_TO_IDLE && old.stance == COVERSTANCE_LOW &&
                now.stance == COVERSTANCE_CROUCH && old.action == COVERACTION_BLIND_AIM)
                transition = COVERANIM_LOW_BLIND_TO_IDLE;
        }
        if (transition)
        {
            info->nextAnim = anim;
            info->nextAnimFadeTime = fadeTime;
            info->nextAnimDuration = duration;
            info->nextAnimSpeed = speed;
            anim = transition;
            fadeTime = 0.0f;
            duration = bgv.cover_anim_fade_time_crch_to_lc_blind.value;
            speed = BLEND_AUTO;
            between = true;
        }
    }
    std::unique_ptr<Player::AnimModifier> modifier;
    if (!between)
    {
        if ((state.flags & COVER_MODE_CORNER_TRANS) == 0)
            fadeTime = Cover_GetSpecialFadeInTime(anim, oldAnim, fadeTime);
        duration = Cover_GetSpecialDuration(anim, oldAnim, duration);
        modifier = Cover_GetSpecialModifier(anim, oldAnim);
    }
    body.anim = COVERANIM_NONE;

    const int32_t action = coverAnims[anim].action;
    if ((action == COVERACTION_WALK || action == COVERACTION_MOVE_AIM_WALK) &&
        (old.action == COVERACTION_IDLE || old.action == COVERACTION_MOVE_AIM))
        sync = false;
    const std::string name = Cover_GetBodyAnimName(state, anim);
    const float length = Cover_GetAnimLength(name);
    if (length < 0.0f)
        return;
    if (speed == BLEND_AUTO)
        speed = duration > 0.0f ? (float)((double)length / duration) : 1.0f;
    else if (speed <= 0.0f)
        speed = 1.0f;
    if (bgv.cover_debug_output_anims.enabled && !bgs->isServer)
        BG_DPrintf("Playing cover anim: %s %f %f %s\n", name.c_str(), speed, fadeTime, Cover_GetModeName(state.flags));
    body.handle = PlayAnim(state, name, 0.0f, fadeTime, speed, sync, startTime, std::move(modifier));
    body.anim = anim;
    info->animFadeTimeLeft = fadeTime;
}

// jb_mp_s: 0x101E8790
static void Cover_SetReloadAnimTimeAndSpeed(CoverAnimState &state, float time)
{
    const WeaponDef *const weapDef = state.weapDef;
    int32_t msec = weapDef->iReloadEndTime;
    if ((state.layerFlags & COVER_LAYER_RELOADING) != 0)
        msec = weapDef->iReloadTime;
    else if ((state.layerFlags & COVER_LAYER_RELOAD_START) != 0)
        msec = weapDef->iReloadStartTime;
    CoverAnimLayer &reload = state.data->reload;
    const float speed =
        (float)((double)reload.handle.GetDuration() / (float)(msec * 0.001000000047497451));
    reload.handle.SetStartTime(time);
    reload.handle.SetAnimSpeed(speed);
    if (state.data->reloadWeapon.anim)
    {
        state.data->reloadWeapon.handle.SetStartTime(time);
        state.data->reloadWeapon.handle.SetAnimSpeed(speed);
    }
}

// jb_mp_s: 0x101E91F0
static void Cover_PlayReloadAnim(CoverAnimState &state, int32_t anim) // my name
{
    bool hasWeapon;
    const std::string name = Cover_GetReloadAnimName(state, anim, &hasWeapon);
    state.data->reload = { PlayAnim(state, name, 2.0f, 0.4f, 1.0f, true, 0.0f), anim };
    if (hasWeapon)
        state.data->reloadWeapon = { PlayAnim(state, Cover_GetWeaponAnimName(name), 3.0f, 0.4f, 1.0f, true, 0.0f),
            anim };
    else
        state.data->reloadWeapon.anim = 0;
}

// jb_mp_s: 0x101EA2F0
static void Cover_HandleReloadAnims(CoverAnimState &state)
{
    constexpr uint32_t reloadFlags = COVER_LAYER_RELOADING | COVER_LAYER_RELOAD_START | COVER_LAYER_RELOAD_END;
    CoverAnimLayer &reload = state.data->reload;
    const uint32_t part = state.layerFlags & reloadFlags;
    const int32_t anim = Cover_GetReloadAnim(state);
    if (!reload.anim || state.info->reloadFlags != part)
    {
        Cover_PlayReloadAnim(state, anim);
        Cover_SetReloadAnimTimeAndSpeed(state, state.info->reloadAnimFrac);
        state.info->reloadFlags = part;
        return;
    }
    if (!reload.handle.IsActive())
        return;
    if ((!state.weapDef->bSegmentedReload || (state.layerFlags & COVER_LAYER_RELOAD_END) != 0) &&
        reload.handle.GetRemainingTime() < 0.30000001f)
    {
        reload.handle.BlendOut(0.3f);
        if (state.data->reloadWeapon.anim)
            state.data->reloadWeapon.handle.BlendOut(0.3f);
        return;
    }
    if (anim != reload.anim && std::strcmp(coverReloadAnims[anim].name, coverReloadAnims[reload.anim].name))
    {
        const float time = reload.handle.GetNormTime();
        Cover_PlayReloadAnim(state, anim);
        Cover_SetReloadAnimTimeAndSpeed(state, time);
    }
}

// jb_mp_s: 0x101E90D0
static void Cover_PlayWeaponSwitchAnim(CoverAnimState &state, int32_t anim, float time) // my name
{
    CoverAnimLayer &layer = state.data->weaponSwitch;
    layer = { PlayAnim(state, Cover_GetAnimNameFromBank(state, coverWeaponSwitchAnims, anim), 4.0f, 0.3f, 1.0f, true,
                  0.0f),
        anim };
    // jb_mp_s: 0x101E8710
    layer.handle.SetStartTime(time);
    layer.handle.SetAnimSpeed(SpeedForTime(layer.handle, state.player->weaponTime));
}

// jb_mp_s: 0x101EA040
static void Cover_HandleWeaponSwitchAnims(CoverAnimState &state)
{
    CoverAnimLayer &layer = state.data->weaponSwitch;
    const int32_t action = (state.layerFlags & COVER_LAYER_DROPPING) != 0 ? COVERACTION_DROP_WEAPON
                                                                          : COVERACTION_RAISE_WEAPON;
    const int32_t anim = Cover_GetWeaponSwitchAnim(state);
    if (!layer.anim)
    {
        Cover_PlayWeaponSwitchAnim(state, anim, 0.0f);
        return;
    }
    if (coverWeaponSwitchAnims[layer.anim].action != action)
    {
        if (action == COVERACTION_RAISE_WEAPON)
        {
            // The body starts again, now with the animation for the new weapon
            CoverAnimLayer &body = state.data->body;
            const float time = body.handle.GetNormTime();
            Cover_PlayAnim(state, body.anim, 0.2f, BLEND_AUTO, true, body.handle.GetSpeed(), 0.0f, true);
            body.handle.SetStartTime(time);
        }
        Cover_PlayWeaponSwitchAnim(state, anim, 0.0f);
        return;
    }
    if (!layer.handle.IsActive())
        return;
    if (action == COVERACTION_RAISE_WEAPON)
    {
        const float left = layer.handle.GetRemainingTime();
        if (left < 0.2000000029802322)
            layer.handle.BlendOut(left);
        return;
    }
    if (anim != layer.anim &&
        std::strcmp(coverWeaponSwitchAnims[anim].name, coverWeaponSwitchAnims[layer.anim].name))
        Cover_PlayWeaponSwitchAnim(state, anim, layer.handle.GetNormTime());
}

// jb_mp_s: 0x101E8FB0, 0x101E86A0
static void Cover_PlayGrenadeAnim(CoverAnimState &state, int32_t anim, float time) // my name
{
    CoverAnimLayer &layer = state.data->grenade;
    layer = { PlayAnim(state, Cover_GetAnimNameFromBank(state, coverGrenadeAnims, anim), 5.0f, 0.4f, 1.0f, true, 0.0f),
        anim };
    layer.handle.SetStartTime(time);
    layer.handle.SetAnimSpeed((float)((double)layer.handle.GetDuration() / Cover_GetGrenadeAnimTime(state)));
}

// jb_mp_s: 0x101E9D70
static void Cover_HandleGrenadeThrowAnims(CoverAnimState &state)
{
    CoverAnimLayer &layer = state.data->grenade;
    const int32_t anim = Cover_GetGrenadeAnim(state);
    if (!layer.anim)
    {
        Cover_PlayGrenadeAnim(state, anim, 0.0f);
        return;
    }
    if (!layer.handle.IsActive())
        return;
    const float time = layer.handle.GetNormTime();
    const float left = layer.handle.GetRemainingTime();
    if ((state.layerFlags & COVER_LAYER_OFFHAND_START) != 0)
    {
        layer.handle.SetAnimSpeed(0.0f); // holds it
    }
    else
    {
        layer.handle.SetStartTime(time);
        layer.handle.SetAnimSpeed((float)((double)layer.handle.GetDuration() / Cover_GetGrenadeAnimTime(state)));
    }
    if (left < 0.1000000014901161)
        layer.handle.BlendOut(0.1f);
    else if (anim != layer.anim && std::strcmp(coverGrenadeAnims[anim].name, coverGrenadeAnims[layer.anim].name))
        Cover_PlayGrenadeAnim(state, anim, time);
}

// jb_mp_s: 0x101E8C10, 0x101E8550
static void Cover_PlayFireAnim(CoverAnimState &state, int32_t anim, float time) // my name
{
    // jb_mp_s: 0x101E7F50
    const std::string name = Cover_GetAnimNameFromBank(state, coverFireAnims, anim) + Cover_GetPumpWeapon(state);
    CoverAnimLayer &layer = state.data->fire;
    CoverAnimLayer &weaponLayer = state.data->fireWeapon;
    layer = { PlayAnim(state, name, 6.0f, 0.4f, 1.0f, true, 0.0f), anim };
    weaponLayer = { PlayAnim(state, Cover_GetWeaponAnimName(name), 7.0f, 0.4f, 1.0f, true, 0.0f), anim };

    float scale = 1.0f;
    if (state.weapDef->impactType == IMPACT_TYPE_SHOTGUN)
        scale = bgv.cover_shotgun_fire_partial_anim_speed_scaler.value;
    else if (IsSw500(state.weapDef))
        scale = 0.3f;
    const float speed = SpeedForTime(layer.handle, (int32_t)((double)state.weapDef->iFireTime * scale));
    layer.handle.SetStartTime(time);
    layer.handle.SetAnimSpeed(speed);
    weaponLayer.handle.SetStartTime(time);
    weaponLayer.handle.SetAnimSpeed(speed);
}

// Shots that only move the arms, over that of the body. False: there is none for this weapon. jb_mp_s: 0x101E9B50
static bool Cover_HandlePartialFireAnims(CoverAnimState &state) // my name
{
    if ((state.flags & (COVER_MODE_MOVE_AIM | COVER_MODE_AIM_LOW_COVER)) == 0 || !Cover_GetPumpWeapon(state))
        return false;
    CoverAnimLayer &layer = state.data->fire;
    const int32_t anim = Cover_GetFireAnim(state);
    if (!layer.anim)
    {
        Cover_PlayFireAnim(state, anim, 0.0f);
        return true;
    }
    if (!layer.handle.IsActive())
        return true;
    if (layer.handle.GetRemainingTime() < 0.30000001f)
    {
        layer.handle.BlendOut(0.3f);
        state.data->fireWeapon.handle.BlendOut(0.3f);
    }
    else if (anim != layer.anim && std::strcmp(coverFireAnims[anim].name, coverFireAnims[layer.anim].name))
    {
        Cover_PlayFireAnim(state, anim, layer.handle.GetNormTime());
    }
    return true;
}

// jb_mp_s: 0x101E8E00
static void Cover_HandleFacialAnims(CoverAnimState &state)
{
    CoverAnimLayer &layer = state.data->face;
    if ((state.flags & 0xDE0) == 0) // moves, peeks, aims or turns a corner
    {
        if (layer.handle.IsActive())
            layer.handle.BlendOut(0.3f);
        layer.anim = 0;
        return;
    }
    const int32_t face =
        (state.layerFlags & COVER_LAYER_RELOADING) != 0 ? COVERFACE_RELOAD : Cover_GetFaceAnim(state);
    if (layer.anim != face + 1)
        layer = { PlayAnim(state, coverFaceAnims[face], 8.0f, 0.3f, 1.0f, false, 0.0f), face + 1 };
    if (face >= COVERFACE_FIRST_FIDGET && layer.handle.IsActive() && state.data->body.handle.IsActive())
        layer.handle.SetStartTime(state.data->body.handle.GetNormTime());
}

// jb_mp_s: 0x101EBAC0
static void Cover_UpdateLayerAnims(CoverAnimState &state)
{
    CoverAnimData &data = *state.data;
    if ((state.layerFlags & (COVER_LAYER_RELOADING | COVER_LAYER_RELOAD_START | COVER_LAYER_RELOAD_END)) != 0)
    {
        Cover_HandleReloadAnims(state);
    }
    else
    {
        Cover_StopLayer(&data.reload);
        Cover_StopLayer(&data.reloadWeapon);
    }
    state.info->reloadAnimFrac = 0.0f;

    if ((state.layerFlags & (COVER_LAYER_DROPPING | COVER_LAYER_RAISING)) != 0)
        Cover_HandleWeaponSwitchAnims(state);
    else
        Cover_StopLayer(&data.weaponSwitch);

    // While peeking and aiming a throw moves the whole body
    if ((state.layerFlags & COVER_LAYER_OFFHAND) != 0 && (state.flags & (COVER_MODE_PEEK | COVER_AIM_MODES)) == 0)
        Cover_HandleGrenadeThrowAnims(state);
    else
        Cover_StopLayer(&data.grenade);

    if ((state.flags & COVER_ATTACKING) == 0 || !Cover_HandlePartialFireAnims(state))
    {
        Cover_StopLayer(&data.fire);
        Cover_StopLayer(&data.fireWeapon);
    }
    Cover_HandleFacialAnims(state);
}

// ---- the body in each mode ----

// jb_mp_s: 0x101EB9C0
static void Cover_PlayEnterCoverAnim(CoverAnimState &state)
{
    const bool standing = (state.info->flags & 1) != 0;
    const bool looksAway = (state.flags & COVER_ENTERS_INTO_AIM) != 0;
    const bool scannedDucked = (state.flags & COVER_SCAN_DUCKED) != 0;
    // jb_mp_s: 0x102000A0
    const bool intoPeek = !looksAway && (state.flags & COVER_EDGE_AHEAD) != 0 &&
        ((state.flags & COVER_SCAN_RIGHT) != 0) == state.right && scannedDucked == state.ducking &&
        (state.flags & (state.right ? COVER_CORNER_RIGHT : COVER_CORNER_LEFT)) != 0;
    int32_t kind;
    if (intoPeek)
        kind = state.ducking ? !standing : 2;
    else if (state.ducking)
        kind = looksAway ? 3 : (4 | !standing);
    else
        kind = 6 | !looksAway;
    const int32_t msec = state.ducking ? bgv.cover_enter_cover_duration_crch.integer
                                       : bgv.cover_enter_cover_duration_stnd.integer;
    Cover_PlayAnim(state, coverEnterAnims[kind][state.right], 0.0f, (float)(msec * 0.001000000047497451), false,
        BLEND_AUTO, 0.0f, true);
}

// The throw while peeking or aiming. jb_mp_s: 0x101EB8A0
static void Cover_PlayFullBodyGrenadeAnim(CoverAnimState &state)
{
    if (BG_GetWeaponDef(state.es->un3.player.offHandIndex)->weapClass != WEAPCLASS_GRENADE)
        return;
    const float time = Cover_GetGrenadeAnimTime(state);
    if (state.info->grenadeTimeLeft <= 0.0f)
        state.info->grenadeTimeLeft = time;
    const int32_t anim = COVERANIM_PEEK_GRENADE + 2 * state.right + state.ducking;
    CoverAnimLayer &body = state.data->body;
    if (body.anim != anim)
        Cover_PlayAnim(state, anim, 0.0f, time, false, BLEND_AUTO, 0.0f, true);
    else if ((state.layerFlags & COVER_LAYER_OFFHAND_START) != 0)
        body.handle.SetAnimSpeed(0.0f);
    else
        body.handle.SetAnimSpeed((float)((double)body.handle.GetDuration() / time));
}

// The side of the walking animations: that of the aim while the player moves and aims.
static bool Cover_IsAnimSideRight(const CoverAnimState &state) // my name
{
    return ((state.flags & (COVER_MODE_MOVE | COVER_MODE_CORNER_TRANS)) != 0 && state.right) ||
        ((state.flags & COVER_MODE_MOVE_AIM) != 0 && (state.flags & COVER_AIMS_RIGHT) != 0);
}

// jb_mp_s: 0x101EB730
static void Cover_PlayMoveAnim(CoverAnimState &state, float fadeTime) // my name
{
    const float frac = state.player->walkAnimFrac;
    const bool right = Cover_IsAnimSideRight(state);
    const bool starts = std::fabs(frac) > 0.0f && state.info->lastWalkAnimFrac == 0.0f;
    if (frac == 0.0f)
    {
        state.info->lastWalkAnimFrac = 0.0f;
        const int32_t anim = right ? (state.ducking ? COVERANIM_IDLE_RIGHT_CROUCH : COVERANIM_IDLE_RIGHT_STAND)
                                   : (state.ducking ? COVERANIM_IDLE_LEFT_CROUCH : COVERANIM_IDLE_LEFT_STAND);
        Cover_PlayAnim(state, anim, fadeTime, BLEND_AUTO, false, BLEND_AUTO, 0.0f, false);
        return;
    }
    const int32_t anim = (right ? COVERANIM_WALK_RIGHT : COVERANIM_WALK_LEFT) + state.ducking;
    const float speed = Cover_CalcAnimSpeed(state, anim);
    Cover_PlayAnim(state, anim, fadeTime, BLEND_AUTO, starts, speed, 0.0f, false);
}

// jb_mp_s: 0x101EB370
static void Cover_PlayMoveAimAnim(CoverAnimState &state, float fadeTime) // my name
{
    const float frac = state.player->walkAnimFrac;
    const bool right = Cover_IsAnimSideRight(state);
    // The weapon is pulled back when something is in the way
    const int32_t retracted =
        (state.layerFlags & COVER_LAYER_BLOCKED_AHEAD) != 0 && state.es->weapon ? 2 : 0;
    if (frac == 0.0f)
    {
        state.info->lastWalkAnimFrac = 0.0f;
        const int32_t anim = (right ? COVERANIM_AIM_IDLE_RIGHT : COVERANIM_AIM_IDLE_LEFT) + state.ducking + retracted;
        Cover_PlayAnim(state, anim, fadeTime, BLEND_AUTO, false, BLEND_AUTO, 0.0f, false);
        return;
    }
    // With the weapon pulled back the DLL uses the animation for forwards also when the player goes back
    int32_t anim;
    const bool blocked = (state.layerFlags & COVER_LAYER_BLOCKED_AHEAD) != 0;
    if (right == (frac > 0.0f))
        anim = (right ? COVERANIM_AIM_WALK_RIGHT : COVERANIM_AIM_WALK_LEFT) + retracted;
    else if (blocked)
        anim = (right ? COVERANIM_AIM_WALK_RIGHT : COVERANIM_AIM_WALK_LEFT) + (state.es->weapon ? 2 : 4);
    else
        anim = (right ? COVERANIM_AIM_WALK_RIGHT : COVERANIM_AIM_WALK_LEFT) + 4;
    anim += state.ducking;
    const float speed = Cover_CalcAnimSpeed(state, anim);
    Cover_PlayAnim(state, anim, fadeTime, BLEND_AUTO, false, speed, 0.0f, false);
}

// jb_mp_s: 0x101EB280
static void Cover_PlayPeekAnim(CoverAnimState &state, float fadeTime)
{
    const int32_t anim = state.right
        ? (state.ducking ? COVERANIM_PEEK_RIGHT_CROUCH : COVERANIM_PEEK_RIGHT_STAND)
        : (state.ducking ? COVERANIM_PEEK_LEFT_CROUCH : COVERANIM_PEEK_LEFT_STAND);
    Cover_PlayAnim(state, anim, fadeTime, BLEND_AUTO, false, BLEND_AUTO, 0.0f, true);
}

// jb_mp_s: 0x101EAD20
static void Cover_PlayAimAnim(CoverAnimState &state)
{
    const int32_t pose = 2 * !state.right + state.ducking;
    const bool blindFire = (state.flags & COVER_BLIND_FIRE) != 0;
    if ((state.flags & COVER_ATTACKING) != 0)
    {
        const float duration = (float)((double)(float)((double)Cover_GetFireAnimTimeScale(state.weapDef) *
                                           state.weapDef->iFireTime) *
            0.001000000047497451);
        Cover_PlayAnim(state, (blindFire ? COVERANIM_BLIND_FIRE : COVERANIM_FIRE) + pose, 0.0f, duration, false,
            BLEND_AUTO, 0.0f, true);
    }
    else if (blindFire)
    {
        Cover_PlayAnim(state, COVERANIM_BLIND_AIM + pose, 0.0f, BLEND_AUTO, false, BLEND_AUTO, 0.0f, true);
    }
    else
    {
        Cover_PlayAnim(state, COVERANIM_AIM_RIGHT_STAND + 2 * pose, 0.3f, BLEND_AUTO, false, BLEND_AUTO, 0.0f, true);
    }
}

// jb_mp_s: 0x101EAB60
static void Cover_PlayAimLowCoverAnim(CoverAnimState &state) // my name
{
    // jb_mp_s: 0x101FDE70
    const bool right = ((state.flags & 0xF00) != 0 && state.right) ||
        ((state.flags & 0x2048) != 0 && (state.flags & COVER_AIMS_RIGHT) != 0);
    const float frac = state.player->walkAnimFrac;
    if ((state.flags & COVER_BLIND_FIRE) != 0)
    {
        int32_t anim = COVERANIM_LOW_BLIND_AIM + !right;
        float duration = BLEND_AUTO;
        if ((state.flags & COVER_ATTACKING) != 0)
        {
            anim = COVERANIM_LOW_BLIND_FIRE + !right;
            duration = (float)((double)(float)((double)Cover_GetFireAnimTimeScale(state.weapDef) *
                                   state.weapDef->iFireTime) *
                0.001000000047497451);
        }
        const int32_t action = coverAnims[state.data->body.anim].action;
        const bool walked = state.data->body.anim > 0 && (action == COVERACTION_WALK || action == 6);
        Cover_PlayAnim(state, anim, 0.0f, duration, walked, BLEND_AUTO, 0.0f, true);
    }
    else if (!state.es->weapon)
    {
        Cover_PlayAnim(state, state.right ? COVERANIM_IDLE_RIGHT_CROUCH : COVERANIM_IDLE_LEFT_CROUCH, 0.3f,
            BLEND_AUTO, false, BLEND_AUTO, 0.0f, true);
    }
    else if (frac == 0.0f)
    {
        state.info->lastWalkAnimFrac = 0.0f;
        Cover_PlayAnim(state, COVERANIM_LOW_AIM + !right, 0.3f, BLEND_AUTO, false, BLEND_AUTO, 0.0f, true);
    }
    else
    {
        const int32_t anim = COVERANIM_LOW_STRAFE + (frac <= 0.0f) + 2 * !right;
        const float speed = (float)(Cover_CalcAnimSpeed(state, anim) * 0.300000011920929);
        Cover_PlayAnim(state, anim, 0.3f, BLEND_AUTO, false, speed, 0.0f, true);
    }
}

// jb_mp_s: 0x101EAAC0
static void Cover_PlayCornerTransAnim(CoverAnimState &state)
{
    const bool back = (state.flags & COVER_CORNER_OPEN) != 0;
    const int32_t anim = (state.right ? COVERANIM_WALK_RIGHT : COVERANIM_WALK_LEFT) + state.ducking + 2 * back;
    Cover_PlayAnim(state, anim, 0.3f, BLEND_AUTO, false, BLEND_AUTO, 0.0f, true);
}

// jb_mp_s: 0x101EA700
static void Cover_PlayDashAnim(CoverAnimState &state, int32_t localClientNum) // my name
{
    coverBGInfo_t *const info = state.info;
    CoverAnimLayer &body = state.data->body;
    const bool own = bgs->isServer ||
        (bgs->isInFirstPerson && bgs->isInFirstPerson(localClientNum, state.es->number));
    const float distSq = own ? info->dashDistSq : state.es->travAnimSpeedScale;
    if ((info->flags & 8) != 0)
        return;

    int32_t anim = body.anim;
    bool fromStart = false;
    if ((state.flags & COVER_COPLANAR_DASH) == 0)
    {
        if (bgv.dash_cover_to_cover.enabled)
        {
            anim = COVERANIM_DASH;
            fromStart = true;
        }
    }
    else
    {
        // The end of a dash along the wall must fit its length
        const bool isShort = (state.layerFlags & COVER_LAYER_SHORT_DASH) != 0;
        const float exitDist = bgv.cover_dash_coplanar_exit_distance.value;
        if (isShort || (float)((double)exitDist * exitDist) > distSq)
        {
            const int32_t exitAnim =
                (isShort ? COVERANIM_COPLANAR_DOOR_IN : COVERANIM_COPLANAR_IN) + !state.right;
            if (isShort)
                info->flags |= 8;
            if (exitAnim == body.anim)
                return;
            const float dist = std::sqrt(distSq);
            const float length = Cover_GetAnimLength(Cover_GetBodyAnimName(state, exitAnim));
            float start = (float)((double)length * (float)(1.0 - (double)dist / exitDist));
            float dashSpeed = bgv.cover_dash_max_speed_coplaner.value;
            if (isShort)
            {
                start = 0.0f;
                dashSpeed = bgv.cover_dash_max_speed_coplaner_short.value;
            }
            else if ((state.layerFlags & COVER_LAYER_LONG_DASH) != 0)
            {
                dashSpeed = bgv.cover_dash_max_speed_coplaner_long.value;
            }
            float speed = (float)(((double)length - start) / (float)((double)dist / dashSpeed));
            if (!std::isfinite(speed))
                speed = 1.0f;
            Cover_PlayAnim(state, exitAnim, 0.3f, BLEND_AUTO, true, speed, start, true);
            return;
        }
        anim = COVERANIM_DASH;
    }

    const float speed = Cover_CalcAnimSpeed(state, anim);
    float start = 0.0f;
    if (!fromStart && body.handle.IsActive())
        start = body.handle.GetPositionSec();
    if (anim != body.anim)
        Cover_PlayAnim(state, anim, bgv.cover_anim_fade_time_dash.value, BLEND_AUTO, true, speed, start, true);
    else if (body.handle.IsActive())
        body.handle.SetAnimSpeed(speed);
}

// jb_mp_s: 0x10266C70. From min to max - 1
static int32_t Cover_Random(int32_t min, int32_t max)
{
    static uint32_t seed = 0x89ABCDEF; // SUQOS: DEVIATION - the DLL shares it with all other code
    seed = 214013 * seed + 2531011;
    return min + (int32_t)(((int64_t)(max - min) * (seed >> 17)) >> 15);
}

// jb_mp_s: 0x101EA610
static void Cover_PlayDashFinishAnim(CoverAnimState &state)
{
    const int32_t oldAnim = state.data->body.anim;
    if (oldAnim >= COVERANIM_SLIDE_IN && oldAnim < COVERANIM_SLIDE_STOP)
        return;
    int32_t anim = state.right ? COVERANIM_SLIDE_IN : COVERANIM_SLIDE_IN_LEFT;
    if ((state.flags & COVER_MUST_DUCK) != 0)
    {
        const bool big = state.weapDef &&
            (state.weapDef->weapClass == WEAPCLASS_ROCKETLAUNCHER || state.weapDef->weapClass == WEAPCLASS_MG);
        anim += big || Cover_Random(0, 3) ? 12 : 6; // two sets
    }
    if ((state.layerFlags & COVER_LAYER_ENTER_SIDE) != 0)
        anim += (state.flags & COVER_AIMS_RIGHT) != 0 ? 1 : 2;
    Cover_PlayAnim(state, anim, 0.1f, bgv.cover_dash_finish_duration.value, true, BLEND_AUTO, 0.0f, true);
}

// Gets up in the same way as the player slid in. jb_mp_s: 0x101EA5B0
static void Cover_PlayDashRecoverAnim(CoverAnimState &state)
{
    const int32_t oldAnim = state.data->body.anim;
    if (oldAnim >= COVERANIM_SLIDE_STOP && oldAnim < COVERANIM_END_OF_SLIDES)
        return;
    int32_t anim = COVERANIM_NONE;
    if (oldAnim >= COVERANIM_SLIDE_IN && oldAnim < COVERANIM_SLIDE_STOP)
        anim = oldAnim + COVERANIM_SLIDE_STOP - COVERANIM_SLIDE_IN;
    Cover_PlayAnim(state, anim, 0.0f, bgv.cover_dash_recover_duration.value, true, BLEND_AUTO, 0.0f, true);
}

// jb_mp_s: 0x101E6FB0
static void Cover_NextFidget(CoverAnimState &state) // my name
{
    coverBGInfo_t *const info = state.info;
    if (!state.es->weapon)
    {
        info->fidgetVariant = 0;
        return;
    }
    info->fidgetInterval = bgv.cover_anim_idle_fidgets_interval_min.integer;
    if (++info->fidgetVariant > bgv.cover_anim_idle_fidgets_num_variants.integer - 1)
        info->fidgetVariant = 0;
}

static void Cover_PlayBodyAnim(CoverAnimState &state, int32_t localClientNum) // my name
{
    const uint32_t flags = state.flags;
    if ((flags & COVER_MODE_ENTER_COVER) != 0)
    {
        Cover_PlayEnterCoverAnim(state);
        Cover_NextFidget(state);
    }
    else if ((state.layerFlags & COVER_LAYER_OFFHAND) != 0 && (flags & (COVER_MODE_PEEK | COVER_AIM_MODES)) != 0)
        Cover_PlayFullBodyGrenadeAnim(state);
    else if ((flags & COVER_MODE_MOVE) != 0)
        Cover_PlayMoveAnim(state, 0.3f);
    else if ((flags & COVER_MODE_MOVE_AIM) != 0)
        Cover_PlayMoveAimAnim(state, 0.3f);
    else if ((flags & COVER_MODE_PEEK) != 0)
        Cover_PlayPeekAnim(state, 0.3f);
    else if ((flags & (COVER_MODE_AIM | COVER_MODE_AIM_AROUND_CORNER)) != 0)
    {
        if (state.es->weapon)
            Cover_PlayAimAnim(state);
        else
            Cover_PlayPeekAnim(state, 0.3f);
    }
    else if ((flags & COVER_MODE_AIM_LOW_COVER) != 0)
        Cover_PlayAimLowCoverAnim(state);
    else if ((flags & COVER_MODE_CORNER_TRANS) != 0)
        Cover_PlayCornerTransAnim(state);
    else if ((flags & COVER_DASH_MODES) != 0)
    {
        if ((flags & COVER_MODE_DASH) != 0)
            Cover_PlayDashAnim(state, localClientNum);
        else if ((flags & COVER_MODE_DASH_FINISH) != 0)
            Cover_PlayDashFinishAnim(state);
        else if ((flags & COVER_MODE_DASH_RECOVER) != 0)
            Cover_PlayDashRecoverAnim(state);
        Cover_NextFidget(state);
    }
}

// The weapon moves with some animations of the body.
static void Cover_UpdateBodyWeaponAnim(CoverAnimState &state) // my name
{
    CoverAnimLayer &body = state.data->body;
    CoverAnimLayer &layer = state.data->bodyWeapon;
    // jb_mp_s: 0x101E7EB0
    const char *const pump = IsFireAnim(body.anim) ? Cover_GetPumpWeapon(state) : nullptr;
    if (!pump)
    {
        Cover_StopLayer(&layer);
        return;
    }
    if (layer.anim != body.anim)
        layer = { PlayAnim(state, Cover_GetWeaponAnimName(Cover_GetBodyAnimName(state, body.anim)), 1.0f, 0.3f, 1.0f,
                      false, 0.0f),
            body.anim };
    else if (layer.handle.IsActive() && body.handle.IsActive())
        layer.handle.SetStartTime(body.handle.GetNormTime());
}

// jb_mp_s: 0x101EBBC0
void Cover_UpdateAnims(int32_t localClientNum, const entityState_t *es, clientInfo_t *ci, int32_t msec)
{
    ci->cover.flags |= 4;
    DObj_s *const obj = bgs->getDObj(es->number, localClientNum);
    if (!obj)
        return;
    coverBGInfo_t *const info = &bgs->clientinfo[es->clientNum].cover;
    if (!DObjHasPlayer(obj))
    {
        DObjCreatePlayer(obj);
        if (!info->animData)
            info->animData = new CoverAnimData;
        info->animData->body = {};
    }
    if (!info->animData)
        return; // SUQOS: DEVIATION - the DLL has no check; the object can have a player from something else

    CoverAnimState state = {};
    state.es = es;
    state.player = &es->lerp.u.player;
    state.flags = es->lerp.u.player.coverStateFlags;
    state.layerFlags = es->lerp.u.player.layerCoverStateFlags;
    state.ducking = (es->lerp.eFlags & EF_CROUCHING) != 0 || (state.flags & COVER_MUST_DUCK) != 0;
    state.right = (state.flags & COVER_FACES_RIGHT) != 0;
    state.weapDef = BG_GetWeaponDef(es->weapon);
    state.info = info;
    state.data = info->animData;
    state.animPlayer = obj->player->player;
    state.msec = msec;

    if ((state.flags & COVER_IN_COVER) != 0)
        Cover_UpdateLayerAnims(state);
    if ((state.flags & (COVER_MODE_MOVE | COVER_MODE_MOVE_AIM | COVER_MODE_AIM_LOW_COVER)) == 0)
        info->lastWalkAnimFrac = 0.0f;
    if ((state.flags & COVER_MODE_EXIT_COVER) == 0)
        info->flags &= ~2u;
    Cover_PlayBodyAnim(state, localClientNum);
    if ((state.flags & COVER_MODE_DASH) == 0)
        info->flags &= ~8u;

    const float frametime = (float)(msec * 0.001000000047497451);
    info->grenadeTimeLeft -= frametime;
    if (info->grenadeTimeLeft < 0.0f)
        info->grenadeTimeLeft = 0.0f;
    info->animFadeTimeLeft -= frametime;
    if (info->nextAnim)
    {
        const Player::AnimHandle &body = state.data->body.handle;
        if (!body.IsActive() || (body.HasEnded() && info->animFadeTimeLeft <= 0.0f))
        {
            // As in the DLL this does nothing, because it is already the next one. It is played a frame later
            Cover_PlayAnim(state, info->nextAnim, info->nextAnimFadeTime, info->nextAnimDuration, false,
                info->nextAnimSpeed, 0.0f, true);
            info->nextAnim = COVERANIM_NONE;
        }
    }
    Cover_UpdateBodyWeaponAnim(state);
}

// jb_mp_s: 0x10207C80
void Cover_Cleanup(int32_t clientNum, DObj_s *obj)
{
    if (obj)
        DObjFreePlayer(obj);
    if (clientNum < com_playerSlots)
        Cover_FreeAnimData(&bgs->clientinfo[clientNum].cover);
}

} // namespace qos
