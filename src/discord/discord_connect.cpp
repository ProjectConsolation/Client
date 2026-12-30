// From component/discord_rpc.cpp of the Client mod: Discord's local pipe, protocol version 1. No library of Discord and
// no login are needed. The pipe is only used on a thread of its own.

#include "discord_connect.h"

#include <cgame/cg_local.h>
#include <client/cl_public.h>
#include <qcommon/com_base.h>
#include <qcommon/qcommon.h>
#include <ui/ui_local.h>

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <thread>

namespace qos
{

using DiscordClock = std::chrono::steady_clock;

enum DiscordOpcode : uint32_t
{
    DISCORD_HANDSHAKE = 0,
    DISCORD_FRAME = 1,
    DISCORD_CLOSE = 2,
    DISCORD_PING = 3,
    DISCORD_PONG = 4,
};

enum DiscordStatus : int32_t
{
    DISCORD_DISCONNECTED,
    DISCORD_READY,
    DISCORD_ACKNOWLEDGED,
    DISCORD_ERROR,
};

struct DiscordActivity
{
    bool enabled = false;
    std::string app, image, details, state;
    int32_t players = 0;
    int32_t maxPlayers = 0;
    int32_t privacy = -1; // 0 private, 1 public, -1 not in a match
    std::time_t matchStart = 0;
};

static constexpr const char *DISCORD_INVITE = "https://discord.gg/XSrTvXJcsw";
static constexpr uint32_t DISCORD_MAX_MESSAGE = 65536;

static std::mutex s_discordMutex; // for the next two
static DiscordActivity s_discordActivity;
static std::string s_discordError;
static std::atomic_bool s_discordStops{ false };
static std::atomic_int s_discordStatus{ DISCORD_DISCONNECTED };
static std::thread s_discordThread;

// ---- the pipe ----

// Everything of the transfer within 100 ms, or false.
static bool Discord_Transfer(HANDLE pipe, char *data, DWORD size, bool writing)
{
    while (size)
    {
        OVERLAPPED operation{};
        operation.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!operation.hEvent)
            return false;
        DWORD done = 0;
        bool ok = writing ? WriteFile(pipe, data, size, &done, &operation) : ReadFile(pipe, data, size, &done, &operation);
        if (!ok && GetLastError() == ERROR_IO_PENDING)
        {
            if (WaitForSingleObject(operation.hEvent, 100) == WAIT_OBJECT_0)
            {
                ok = GetOverlappedResult(pipe, &operation, &done, FALSE);
            }
            else
            {
                CancelIoEx(pipe, &operation);
                GetOverlappedResult(pipe, &operation, &done, TRUE);
            }
        }
        CloseHandle(operation.hEvent);
        if (!ok || !done || done > size)
            return false;
        data += done;
        size -= done;
    }
    return true;
}

static bool Discord_Send(HANDLE pipe, uint32_t opcode, const std::string &json)
{
    const uint32_t header[2] = { opcode, (uint32_t)json.size() };
    std::string frame((const char *)header, sizeof(header));
    frame += json;
    return Discord_Transfer(pipe, frame.data(), (DWORD)frame.size(), true);
}

// The game's texts are in the code page of Windows, JSON is UTF-8.
static std::string Discord_Quote(const std::string &text)
{
    std::string result = "\"";
    for (const unsigned char c : text)
    {
        if (c == '"' || c == '\\')
            (result += '\\') += (char)c;
        else if (c < 0x20)
            result += ' ';
        else if (c < 0x80)
            result += (char)c;
        else
            ((result += (char)(0xC0 | c >> 6))) += (char)(0x80 | (c & 0x3F));
    }
    return result += '"';
}

static std::string Discord_ActivityMessage(const DiscordActivity &value, const std::string &nonce)
{
    std::string json = "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string(GetCurrentProcessId()) + ",\"activity\":";
    if (!value.enabled)
    {
        json += "null";
    }
    else
    {
        json += "{\"details\":" + Discord_Quote(value.details) + ",\"state\":" + Discord_Quote(value.state);
        if (value.maxPlayers > 0)
        {
            json += ",\"party\":{";
            if (value.privacy >= 0)
                json += "\"privacy\":" + std::to_string(value.privacy) + ",";
            json += "\"size\":[" + std::to_string(value.players) + "," + std::to_string(value.maxPlayers) + "]}";
        }
        if (value.matchStart > 0)
            json += ",\"timestamps\":{\"start\":" + std::to_string((long long)value.matchStart) + "}";
        if (!value.image.empty())
            json += ",\"assets\":{\"large_image\":" + Discord_Quote(value.image) +
                ",\"large_text\":\"Click to visit on GitHub.\","
                "\"large_url\":\"https://github.com/ProjectConsolation/Client\"}";
        json += std::string(",\"buttons\":[{\"label\":\"Join Discord\",\"url\":\"") + DISCORD_INVITE + "\"}]}";
    }
    return json + "},\"nonce\":" + Discord_Quote(nonce) + "}";
}

// The value of a string in an answer of Discord. "" when there is none.
static std::string Discord_FindString(const std::string &json, const char *key)
{
    const std::string quoted = std::string("\"") + key + "\"";
    for (size_t pos = json.find(quoted); pos != std::string::npos; pos = json.find(quoted, pos + 1))
    {
        size_t i = json.find_first_not_of(" \t\r\n", pos + quoted.size());
        if (i == std::string::npos || json[i] != ':')
            continue;
        i = json.find_first_not_of(" \t\r\n", i + 1);
        if (i == std::string::npos || json[i] != '"')
            continue;
        std::string value;
        for (++i; i < json.size() && json[i] != '"'; ++i)
        {
            if (json[i] == '\\' && i + 1 < json.size())
                ++i;
            value += json[i];
        }
        return value;
    }
    return {};
}

static bool Discord_IsValidId(const std::string &id)
{
    return id.size() >= 16 && id.size() <= 20 && id.find_first_not_of("0123456789") == std::string::npos;
}

struct DiscordPipe
{
    HANDLE handle = INVALID_HANDLE_VALUE;
    std::string app;
    std::string nonce; // of the message that waits for its answer
    std::string lastActivity;
    uint32_t sequence = 0;
    DiscordClock::time_point retryTime, sendTime, connectTime;

    bool IsOpen() const { return handle != INVALID_HANDLE_VALUE; }
    void Close()
    {
        if (IsOpen())
            CloseHandle(handle);
        handle = INVALID_HANDLE_VALUE;
        s_discordStatus = DISCORD_DISCONNECTED;
        lastActivity.clear();
        nonce.clear();
        retryTime = DiscordClock::now() + std::chrono::seconds(5);
    }
    void Open(const std::string &appId)
    {
        for (int32_t i = 0; i < 10 && !IsOpen(); ++i)
        {
            const std::string path = "\\\\?\\pipe\\discord-ipc-" + std::to_string(i);
            handle = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                FILE_FLAG_OVERLAPPED, nullptr);
        }
        app = appId;
        connectTime = DiscordClock::now();
        if (!IsOpen() || !Discord_Send(handle, DISCORD_HANDSHAKE, "{\"v\":1,\"client_id\":\"" + app + "\"}"))
            Close();
    }
    void Receive();
    void Update(const DiscordActivity &value);
};

void DiscordPipe::Receive()
{
    DWORD available = 0;
    if (!PeekNamedPipe(handle, nullptr, 0, nullptr, &available, nullptr))
        return Close();
    if (available < 8)
        return;
    uint32_t header[2]{};
    DWORD peeked = 0;
    if (!PeekNamedPipe(handle, header, sizeof(header), &peeked, nullptr, nullptr) || peeked != sizeof(header)
        || header[1] > DISCORD_MAX_MESSAGE)
        return Close();
    if (available < 8 + header[1])
        return;
    std::string body(header[1], '\0');
    if (!Discord_Transfer(handle, (char *)header, sizeof(header), false)
        || !Discord_Transfer(handle, body.data(), header[1], false))
        return Close();
    if (header[0] == DISCORD_PING)
    {
        if (!Discord_Send(handle, DISCORD_PONG, body))
            Close();
        return;
    }
    if (header[0] == DISCORD_CLOSE)
        return Close();
    if (header[0] != DISCORD_FRAME)
        return;
    const std::string event = Discord_FindString(body, "evt");
    if (event == "ERROR")
    {
        {
            std::lock_guard lock(s_discordMutex);
            s_discordError = Discord_FindString(body, "message").substr(0, 256);
        }
        Close();
        s_discordStatus = DISCORD_ERROR;
        return;
    }
    if (event == "READY")
        s_discordStatus = DISCORD_READY;
    if (!nonce.empty() && Discord_FindString(body, "nonce") == nonce && Discord_FindString(body, "cmd") == "SET_ACTIVITY")
    {
        s_discordStatus = DISCORD_ACKNOWLEDGED;
        nonce.clear();
    }
}

void DiscordPipe::Update(const DiscordActivity &value)
{
    const auto now = DiscordClock::now();
    if (!value.enabled || !Discord_IsValidId(value.app) || (IsOpen() && app != value.app))
    {
        if (IsOpen())
        {
            Discord_Send(handle, DISCORD_FRAME, Discord_ActivityMessage({}, "clear"));
            Close();
        }
        return;
    }
    if (!IsOpen())
    {
        if (now >= retryTime)
            Open(value.app);
        return;
    }
    Receive();
    if (!IsOpen())
        return;
    const std::string key = value.details + '\n' + value.state + '\n' + value.image + '\n'
        + std::to_string((long long)value.matchStart) + '\n' + std::to_string(value.privacy);
    // Discord takes one change in 15 seconds
    const auto sinceSent = now - sendTime;
    if (s_discordStatus > DISCORD_DISCONNECTED && nonce.empty() && sinceSent >= std::chrono::seconds(15)
        && (key != lastActivity || sinceSent >= std::chrono::seconds(60)))
    {
        nonce = std::to_string(++sequence);
        sendTime = now;
        lastActivity = key;
        if (!Discord_Send(handle, DISCORD_FRAME, Discord_ActivityMessage(value, nonce)))
            return Close();
    }
    if ((s_discordStatus == DISCORD_DISCONNECTED && now - connectTime > std::chrono::seconds(10))
        || (!nonce.empty() && now - sendTime > std::chrono::seconds(10)))
        Close();
}

static void Discord_Thread()
{
    DiscordPipe pipe;
    while (!s_discordStops)
    {
        DiscordActivity value;
        {
            std::lock_guard lock(s_discordMutex);
            value = s_discordActivity;
        }
        pipe.Update(value);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (pipe.IsOpen())
    {
        Discord_Send(pipe.handle, DISCORD_FRAME, Discord_ActivityMessage({}, "shutdown"));
        pipe.Close();
    }
}

// ---- what is shown ----

// The names of the pictures that the project has at Discord. For other maps the picture of the menu is shown.
static std::string Discord_MapImage(const std::string &map, const std::string &fallback)
{
    static constexpr const char *pictures[][2] = {
        { "mp_barge", "mp_barge_preview" }, { "mp_constructionsite", "mp_constructionsite_preview" },
        { "mp_docks", "mp_docks_preview" }, { "mp_ecohotel", "mp_ecohotel_preview" },
        { "mp_embassy", "mp_embassy_preview" }, { "mp_facility", "mp_chemicalplant_preview" },
        { "mp_italia", "mp_italia_preview" }, { "mp_miamiconcourse", "mp_concourse_preview" },
        { "mp_rooftop", "mp_rooftops_preview" }, { "mp_sauna", "mp_spa_preview" },
        { "mp_sciencecenter", "mp_sciencecenter_preview" }, { "mp_siena", "mp_siena_preview" },
        { "mp_bags", "mp_bags_preview" }, { "mp_dam", "mp_dam_preview" },
        { "mp_canals", "mp_canals_preview" }, { "mp_cistern", "mp_cistern_preview" },
    };
    if (fallback.empty())
        return {}; // no pictures wanted
    for (const auto &[name, picture] : pictures)
        if (!_stricmp(map.c_str(), name))
            return picture;
    return fallback;
}

static std::string Discord_CleanText(const char *text)
{
    std::string result;
    for (; text && *text && result.size() < 128; ++text)
    {
        if (*text == '^' && text[1] >= '0' && text[1] <= '9')
            ++text;
        else if ((unsigned char)*text >= 0x20)
            result += *text;
    }
    return result;
}

// The names in the lists of the menus are references with an @ in front.
static std::string Discord_Translate(const char *reference)
{
    return Discord_CleanText(UI_SafeTranslateString(*reference == '@' ? reference + 1 : reference));
}

static std::string Discord_MapName(const std::string &map)
{
    int32_t length = 0;
    const char *const name = UI_GetMapDisplayNameFromPartialLoadNameMatch(map.c_str(), &length);
    return name && length == (int32_t)map.size() ? Discord_Translate(name) : map;
}

static void Discord_UpdateActivity()
{
    static std::string matchMap;
    static std::time_t matchStart;

    DiscordActivity value;
    value.enabled = base::Dvar_Number("cl_discordRichPresence") != 0.0;
    value.app = base::Dvar_Text("cl_discordApplicationId");
    value.image = std::string(base::Dvar_Text("cl_discordImage")).substr(0, 128);
    if (CL_GetConnectionState() == CA_ACTIVE && cg.nextSnap)
    {
        std::string map = cgs.mapname; // maps/mp/<name>.d3dbsp
        map.erase(0, map.find_last_of('/') + 1);
        map.erase((std::min)(map.find('.'), map.size()));
        if (!matchStart || matchMap != map)
        {
            matchStart = std::time(nullptr);
            matchMap = map;
        }
        value.matchStart = matchStart;
        value.image = Discord_MapImage(map, value.image);
        value.details = "Playing " + Discord_Translate(UI_GetGameTypeDisplayName(cgs.gametype))
            + " on " + Discord_MapName(map);
        const bool isPrivate = base::Dvar_Number("systemlink") != 0.0 || base::Dvar_Number("xblive_privatematch") != 0.0
            || base::Dvar_Number("onlinegame") == 0.0;
        value.privacy = isPrivate ? 0 : 1;
        value.state = isPrivate ? "Private Match" : "Public Match";
        value.players = cg.nextSnap->numClients;
        value.maxPlayers = cgs.maxclients;
        if (value.maxPlayers > 0)
            value.state += " | " + std::to_string(value.players) + " of " + std::to_string(value.maxPlayers) + " players";
    }
    else
    {
        matchStart = 0;
        matchMap.clear();
        value.details = "In the menus";
        value.state = "Project: Consolation";
    }
    std::lock_guard lock(s_discordMutex);
    s_discordActivity = std::move(value);
}

static void Discord_OpenInvite()
{
    ShellExecuteA(nullptr, "open", DISCORD_INVITE, nullptr, nullptr, SW_SHOWNORMAL);
}

static void Discord_PrintStatus()
{
    static constexpr const char *texts[] = { "disconnected or disabled", "Discord is ready", "activity acknowledged",
        "Discord error" };
    base::Print(0, "[Discord] %s\n", texts[s_discordStatus]);
    std::lock_guard lock(s_discordMutex);
    base::Print(0, "[Discord] Shown: %s, %s\n", s_discordActivity.details.c_str(), s_discordActivity.state.c_str());
    base::Print(0, "[Discord] Picture: %s\n", s_discordActivity.image.empty() ? "<none>" : s_discordActivity.image.c_str());
    if (!s_discordError.empty())
        base::Print(0, "[Discord] Last error: %s\n", s_discordError.c_str());
}

void Discord_Init()
{
    // SUQOS: DEVIATION - as in the Client mod: the game opened the guide of Games for Windows Live here
    base::Command_Add("xshowguideui", Discord_OpenInvite);
    base::Command_Add("open_discord", Discord_OpenInvite);
    base::Command_Add("discordRpcStatus", Discord_PrintStatus);
    ::Dvar_RegisterBool("cl_discordRichPresence", true, DVAR_ARCHIVE, "Show in your Discord profile what you play");
    ::Dvar_RegisterString("cl_discordApplicationId", "1469023860073693278", DVAR_ARCHIVE, "Public application ID at Discord");
    ::Dvar_RegisterString("cl_discordImage", "consolation", DVAR_ARCHIVE,
        "Picture at Discord in the menus and for unknown maps; empty: no pictures");
    if (base::Base_IsUnattended())
        return; // a test run tells nobody
    Discord_UpdateActivity();
    s_discordThread = std::thread(Discord_Thread);
}

void Discord_Shutdown()
{
    s_discordStops = true;
    if (s_discordThread.joinable())
        s_discordThread.join();
}

void Discord_Frame()
{
    static int32_t nextTime;
    const int32_t now = base::Milliseconds();
    if (now < nextTime)
        return;
    nextTime = now + 1000;
    Discord_UpdateActivity();
}

} // namespace qos
