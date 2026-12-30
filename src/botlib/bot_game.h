#pragma once

// What the bots need of the game. The bots themselves are those of the Client mod (its component/botlib): the same
// code on SUQOS's own structs instead of addresses of the DLL.

#include "game/g_local.h"
#include "game/g_script.h"
#include "bgame/bg_weapons.h"
#include "database/zone/load_weapon.h"
#include "database/zone/load_world.h"
#include "qcommon/cm_public.h"
#include "qcommon/cm_surfaceflags.h"
#include "qcommon/com_configstrings.h"
#include "server/sv_local.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

struct dvar_s;

namespace qos::bots
{
    constexpr int clientLimit = MAX_CLIENTS - 1; // the last client number

    constexpr uint32_t BUTTON_BREATH = 0x2000; // my name

    constexpr uint32_t MASK_BOT_WORLD = 0x806831;
    constexpr uint32_t MASK_BOT_SIGHT = MASK_BOT_WORLD | CONTENTS_FOLIAGE | CONTENTS_AI_NOSIGHT;
    constexpr uint32_t MASK_BOT_SIGHT_GLASS = MASK_BOT_SIGHT & ~CONTENTS_GLASS;

    // How the DLL's bullets go through walls
    constexpr int maxBulletPenetrations = 10;
    constexpr float bulletSurfaceDepth = 1.0f;
    constexpr float bulletAdvanceThroughSurface = 0.135f;
    constexpr float bulletAdvancePastExit = 0.01f;

    // The classes that the bots think in. WeaponClassOf makes them from weapClass_t.
    enum BotWeapClass : int
    {
        weapClassRifle = 0,
        weapClassSniper = 1,
        weapClassMg = 2,
        weapClassSmg = 3,
        weapClassSpread = 4,
        weapClassPistol = 5,
        weapClassGrenade = 6,
        weapClassOther = 7,
    };

    struct Bounds
    {
        float midPoint[3];
        float halfSize[3];
    };

    // ---- the server ----

    int BotMaxClients();
    gentity_t* AddNamedTestClient(const char* name); // null when there is no room
    // Brings a bot back into the world after a map load. True: it had a message half sent.
    bool ReenterTestClient(client_t* client);
    inline gentity_t* EntityOf(const client_t* client) // null: not in the game yet
    {
        return client->gentity ? &g_entities[ClientNum(client)] : nullptr;
    }
    inline playerState_t* SV_GetPlayerstateForClientNum(int clientNum) { return &level.clients[clientNum].ps; }
    int Sys_Milliseconds();

    // ---- the world ----

    // Against everything: the map, its static models and all entities, by their boxes.
    void BotTrace(trace_t* results, const float* start, const float* end, const Bounds* bounds, uint32_t contentmask);
    bool SV_EntityContactBounds(const float* bounds, const gentity_t* entity);

    // ---- weapons ----

    const WeaponDef* BotWeaponDef(int index); // null for a number that is not used
    const char* BG_GetWeaponName(int index);
    int WeaponClassOf(const WeaponDef* weaponDef);

    inline bool HasWeapon(const playerState_t* playerState, int index)
    {
        return index > 0 && index < MAX_WEAPONS
            && (playerState->weapons[index >> 5] & (1u << (index & 31))) != 0;
    }

    template <typename Visitor>
    int VisitHeldWeapons(const playerState_t* playerState, Visitor visit)
    {
        constexpr weapInventoryType_t order[] = { WEAPINVENTORY_PRIMARY, WEAPINVENTORY_POWER, WEAPINVENTORY_SIDEARM,
                                                  WEAPINVENTORY_OFFHAND, WEAPINVENTORY_ITEM, WEAPINVENTORY_ALTMODE };
        for (const weapInventoryType_t inventory : order)
        {
            for (int index = 1; index < MAX_WEAPONS; ++index)
            {
                if (!HasWeapon(playerState, index))
                {
                    continue;
                }
                const WeaponDef* const weaponDef = BotWeaponDef(index);
                if (weaponDef && weaponDef->inventoryType == inventory && visit(index))
                {
                    return index;
                }
            }
        }
        return 0;
    }

    // ---- dvars, commands, output ----

    using BotDvar = ::dvar_s;
    BotDvar* BotRegisterInt(const char* name, int value, int minValue, int maxValue, const char* description);
    int DvarInteger(const BotDvar* dvar); // 0 for null
    bool TrySetDvarInt(const char* name, int value); // false: there is no such dvar
    bool TryReadDvarInt(const char* name, int& out);
    void AddBotCommand(const char* name, void (*callback)());
    int BotArgCount();
    const char* BotArg(int index);
    void BotCommandText(const char* text);
    void BotPrint(const char* format, ...); // to the console

    // The folder of the bots' files, with a slash at the end. "" when there is none.
    std::string HostFolder();
    // Takes over a copy of the file that the Client mod has in the game folder, when we have none yet.
    void ImportBotFile(const std::string& relativePath);
}
