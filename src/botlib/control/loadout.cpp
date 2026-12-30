#include "botlib/control/loadout.h"
#include "botlib/control/state.h"

#include <cstdio>
#include <cstring>

namespace qos::bots
{
    static void Append(char* out, std::size_t outSize, const char* lead, const char* text, const char* tail)
    {
        const std::size_t used = std::strlen(out);
        _snprintf_s(out + used, outSize - used, _TRUNCATE, "%s%s%s", lead, text, tail);
    }


    static bool TryBuildResponse(const Loadout& loadout, char* out, std::size_t outSize)
    {
        if (!loadout.primary || !loadout.sidearm)
        {
            return false;
        }

        out[0] = '\0';
        Append(out, outSize, "class/default_mp/primary/", loadout.primary, "");
        if (loadout.primaryAttachment)
        {
            Append(out, outSize, "_", loadout.primaryAttachment, "");
        }
        Append(out, outSize, "/sidearm/", loadout.sidearm, "");
        if (loadout.sidearmAttachment)
        {
            Append(out, outSize, "_", loadout.sidearmAttachment, "");
        }

        const char* lead = "/gren/";
        for (const char* grenade : loadout.grenades)
        {
            if (grenade)
            {
                Append(out, outSize, lead, grenade, "=1");
                lead = "+";
            }
        }
        if (loadout.gadgets[0])
        {
            Append(out, outSize, "/gadget1/", loadout.gadgets[0], "");
        }
        if (loadout.gadgets[1])
        {
            Append(out, outSize, "/gadget2/", loadout.gadgets[1], "");
        }
        Append(out, outSize, "/skin/", "SKIN_GENERIC_ONE", "");
        return true;
    }


    const char* BuildClassResponse(int clientNum)
    {
        static char response[512];
        if (clientNum < 0 || clientNum > clientLimit
            || !TryBuildResponse(bots[clientNum].loadout, response, sizeof(response)))
        {
            return "class/default_mp/primary/saf45_mp/sidearm/p99_mp/gren/flash_grenade_mp=1/skin/SKIN_GENERIC_ONE";
        }
        return response;
    }


    bool TryWriteLoadout(int clientNum, const Loadout& loadout)
    {
        if (!loadout.primary || !loadout.sidearm)
        {
            BotLog("loadout client %d has no primary or sidearm", clientNum);
            return false;
        }
        return true;
    }
}
