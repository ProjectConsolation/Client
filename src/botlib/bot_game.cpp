#include "botlib/bot_game.h"

#include "qcommon/com_base.h"

#include <Windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstdlib>

namespace qos::bots
{
    int BotMaxClients()
    {
        return std::min<int>(sv_maxclients.Int(), clientLimit + 1);
    }

    int Sys_Milliseconds()
    {
        return base::Milliseconds();
    }

    static std::string WithInfoValue(const std::string& info, const std::string& key, const std::string& value)
    {
        std::string out;
        std::size_t pos = 0;
        while (pos < info.size())
        {
            const std::size_t keyStart = info[pos] == '\\' ? pos + 1 : pos;
            const std::size_t keyEnd = info.find('\\', keyStart);
            if (keyEnd == std::string::npos)
            {
                break;
            }
            const std::size_t valueEnd = std::min<std::size_t>(info.find('\\', keyEnd + 1), info.size());
            const std::string name = info.substr(keyStart, keyEnd - keyStart);
            if (_stricmp(name.c_str(), key.c_str()) != 0)
            {
                out += '\\' + name + '\\' + info.substr(keyEnd + 1, valueEnd - keyEnd - 1);
            }
            pos = valueEnd;
        }
        return out + '\\' + key + '\\' + value;
    }

    gentity_t* AddNamedTestClient(const char* name)
    {
        const int clientNum = SV_AddTestClient();
        if (clientNum < 0 || clientNum > clientLimit)
        {
            return nullptr;
        }
        gentity_t* const entity = &g_entities[clientNum];
        client_t& client = svs->clients[clientNum];
        if (!name || !*name)
        {
            return entity;
        }
        std::string info(client.userinfo);
        info = WithInfoValue(info, "name", name);
        info = WithInfoValue(info, "clanAbbrev", "");
        if (info.size() >= sizeof(client.userinfo))
        {
            return entity;
        }
        strcpy_s(client.userinfo, info.c_str());
        strncpy_s(client.name, name, _TRUNCATE);
        sv_game.clientUserinfoChanged(clientNum);
        return entity;
    }

    bool ReenterTestClient(client_t* client)
    {
        const bool hadUnsent = client->netchan.unsentFragments != 0;
        client->netchan.unsentFragments = 0;
        SV_SendClientGameState(client);
        if (client->state == CS_CLIENTLOADING)
        {
            static constexpr usercmd_t cmd{};
            SV_ClientEnterWorld(client, &cmd);
        }
        return hadUnsent;
    }

    void BotTrace(trace_t* results, const float* start, const float* end, const Bounds* bounds, uint32_t contentmask)
    {
        float half[3] = { bounds->halfSize[0], bounds->halfSize[1], bounds->halfSize[2] };
        // A box that is wider than high would hit nothing
        const float radius = std::min<float>(half[0], half[1]);
        if (half[2] < radius)
        {
            half[2] = 2.0f * radius - half[2];
        }
        float mins[3];
        float maxs[3];
        for (int axis = 0; axis < 3; ++axis)
        {
            mins[axis] = bounds->midPoint[axis] - half[axis];
            maxs[axis] = bounds->midPoint[axis] + half[axis];
        }
        G_TraceEverything(results, start, mins, maxs, end, contentmask);
    }

    bool SV_EntityContactBounds(const float* bounds, const gentity_t* entity)
    {
        const float mins[3] = { bounds[0] - bounds[3], bounds[1] - bounds[4], bounds[2] - bounds[5] };
        const float maxs[3] = { bounds[0] + bounds[3], bounds[1] + bounds[4], bounds[2] + bounds[5] };
        return SV_EntityContact(mins, maxs, entity);
    }

    const WeaponDef* BotWeaponDef(int index)
    {
        return index >= 0 && index < BG_GetNumWeapons() ? BG_GetWeaponDef(index) : nullptr;
    }

    const char* BG_GetWeaponName(int index)
    {
        const WeaponDef* const weaponDef = BotWeaponDef(index);
        return weaponDef ? weaponDef->szInternalName : nullptr;
    }

    BotDvar* BotRegisterInt(const char* name, int value, int minValue, int maxValue, const char* description)
    {
        base::DvarDef def;
        def.name = name;
        def.type = base::DvarType::Int;
        def.reset.integer = value;
        def.intMin = minValue;
        def.intMax = maxValue;
        def.description = description;
        return base::Dvar_Register(def);
    }

    int DvarInteger(const BotDvar* dvar)
    {
        if (!dvar)
        {
            return 0;
        }
        base::DvarValue value;
        base::Dvar_Read(dvar, &value);
        return value.integer;
    }

    bool TrySetDvarInt(const char* name, int value)
    {
        if (!base::Dvar_Find(name))
        {
            return false;
        }
        base::Dvar_SetText(name, std::to_string(value).c_str());
        return true;
    }

    bool TryReadDvarInt(const char* name, int& out)
    {
        if (!base::Dvar_Find(name))
        {
            return false;
        }
        out = static_cast<int>(base::Dvar_Number(name));
        return true;
    }

    void AddBotCommand(const char* name, void (*callback)())
    {
        base::Command_Add(name, callback);
    }

    int BotArgCount()
    {
        return base::Command_ArgCount();
    }

    const char* BotArg(int index)
    {
        return base::Command_Arg(index);
    }

    void BotCommandText(const char* text)
    {
        base::Command_AddText(text);
    }

    void BotPrint(const char* format, ...)
    {
        char line[2048];
        va_list args;
        va_start(args, format);
        vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        std::string text(line);
        if (text.empty() || text.back() != '\n')
        {
            text += '\n';
        }
        base::Print(0, "%s", text.c_str());
    }

    std::string HostFolder()
    {
        const char* const folder = std::getenv("LOCALAPPDATA");
        return folder ? std::string(folder) + "\\SUQOS\\" : std::string();
    }

    void ImportBotFile(const std::string& relativePath)
    {
        const std::string source = std::string(base::GameFolder()) + "\\consolation\\" + relativePath;
        const std::string target = HostFolder() + relativePath;
        if (CopyFileA(source.c_str(), target.c_str(), TRUE))
        {
            BotPrint("bots: took over a copy of %s", source.c_str());
        }
    }
}
