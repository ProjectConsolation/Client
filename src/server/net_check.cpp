// suqos_connectcheck: the server and the client against each other, with a game module that only makes random states.
//   suqos_connectcheck [-v] [seed]
// 1. two netchans with messages of every size, without and with packets that are lost, doubled and out of order
// 2. a local game over the loopback: connect, stats, gamestate, a restart and a map change
// 3. ten thousand server frames over such a bad network, with a restart, a map change, a disconnect and a new
//    connection, old frames (kill cam), and the rate of an online game for the last part
// What the client reads must be what the server has: every snapshot, server command, configstring and user command.
// The coders themselves are compared with the DLL's by suqos_netcheck. No sockets, no files.

#include "client/cl_local.h"
#include "net_udp.h"
#include "net_session.h"
#include "sv_local.h"

#include <algorithm>
#include <chrono>
#include <thread>
#include <cfloat>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

static int32_t s_coderWarnings;

// For msg_netfields.cpp.
void Com_Printf(int, const char *, ...)
{
}

void Com_PrintWarning(int, const char *fmt, ...)
{
    if (++s_coderWarnings > 10)
        return;
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
    printf("\n");
}

namespace qos
{

// ---------------------------------------------------------------------------------------------------------------------
// Results

struct NetCheckError : std::runtime_error
{
    NetCheckError(int32_t errorCode, const char *text) : std::runtime_error(text), code(errorCode) {}
    int32_t code;
};

struct CheckCounts
{
    int32_t errors;
    int32_t warnings;
    int32_t netchanMessages;
    int32_t serverFrames;
    int32_t snapshots;
    int32_t deltaSnapshots;
    int32_t oldSnapshots; // of the map before
    int32_t killcamSnapshots;
    int32_t entities;
    int32_t clients;
    int32_t serverCommands;
    int32_t configstringChecks;
    int32_t userCommands;
    int32_t archivedStates;
    int32_t packets;
    int32_t lost;
    int32_t doubled;
    int32_t clockStepsBack;
    int32_t oldPredictions;
};
static CheckCounts s_counts;
static bool s_verbose;
static int32_t s_now = 1000; // Sys_Milliseconds
static std::mt19937 s_random;

static void Fail(const char *format, ...)
{
    // Some of each kind, so that one does not hide another.
    static std::map<const char *, int32_t> kinds;
    ++s_counts.errors;
    if (++kinds[format] > 6)
        return;
    va_list args;
    va_start(args, format);
    printf("ERROR at %i ms: ", s_now);
    vprintf(format, args);
    printf("\n");
    va_end(args);
}

static int32_t Random(int32_t count) // 0 to count - 1
{
    return static_cast<int32_t>(s_random() % static_cast<uint32_t>(count));
}

static bool Chance(int32_t percent)
{
    return Random(100) < percent;
}

static std::string RandomText(int32_t length)
{
    std::string text;
    for (int32_t i = 0; i < length; ++i)
        text += static_cast<char>("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-."[Random(65)]);
    return text;
}

// ---------------------------------------------------------------------------------------------------------------------
// The engine: dvars, commands, prints

struct CheckDvar
{
    NetDvarDef def;
    std::string name;
    std::string text;
    NetDvarValue value;
    bool modified;
};

struct NameLess
{
    bool operator()(const std::string &a, const std::string &b) const
    {
        return Net_StrICmp(a.c_str(), b.c_str()) < 0;
    }
};

static std::map<std::string, CheckDvar, NameLess> s_dvars;
static std::map<std::string, NetCommandFunction, NameLess> s_commands;
static std::string s_commandText;
static uint32_t s_modifiedFlags;

static void StoreDvar(CheckDvar *dvar, const char *text)
{
    const bool isBool = dvar->def.type == NET_DVAR_BOOL;
    std::string newText = isBool ? (atoi(text) ? "1" : "0") : text;
    if (newText != dvar->text)
    {
        dvar->modified = true;
        s_modifiedFlags |= dvar->def.flags;
    }
    dvar->text = newText;
    switch (dvar->def.type)
    {
    case NET_DVAR_BOOL:
        dvar->value.enabled = atoi(text) != 0;
        break;
    case NET_DVAR_INT:
        dvar->value.integer = atoi(text);
        break;
    case NET_DVAR_FLOAT:
        dvar->value.value = static_cast<float>(atof(text));
        break;
    case NET_DVAR_STRING:
        dvar->value.string = dvar->text.c_str();
        break;
    }
}

static const NetDvarValue *RegisterDvar(const NetDvarDef &def)
{
    const auto [entry, isNew] = s_dvars.try_emplace(def.name);
    CheckDvar &dvar = entry->second;
    const std::string old = isNew ? def.defaultValue : dvar.text;
    dvar.def = def;
    dvar.name = def.name;
    dvar.def.name = dvar.name.c_str();
    StoreDvar(&dvar, old.c_str());
    return &dvar.value;
}

static const char *DvarString(const char *name)
{
    const auto entry = s_dvars.find(name);
    return entry == s_dvars.end() ? "" : entry->second.text.c_str();
}

static void SetDvar(const char *name, const char *value)
{
    const std::string text = value; // it can be the dvar's own
    if (s_dvars.find(name) == s_dvars.end())
        RegisterDvar({name, NET_DVAR_STRING, "", 0, 0, 0, "External Dvar"});
    StoreDvar(&s_dvars.find(name)->second, text.c_str());
}

static void RunCommands()
{
    while (!s_commandText.empty())
    {
        const size_t end = s_commandText.find('\n');
        const std::string line = s_commandText.substr(0, end);
        s_commandText.erase(0, end == std::string::npos ? end : end + 1);
        const NetArgs args(line.c_str());
        const auto command = s_commands.find(args[0]);
        if (command != s_commands.end())
            command->second(args);
        else if (args.Count())
            printf("unknown command: %s\n", line.c_str());
    }
}

static NetHost MakeHost()
{
    NetHost host;
    host.print = [](int32_t, const char *text) {
        if (s_verbose)
            printf("%s", text);
    };
    host.printDeveloper = host.print;
    host.printWarning = [](int32_t, const char *text) {
        if (++s_counts.warnings <= 20)
            printf("warning at %i ms: %s\n", s_now, text);
    };
    host.error = [](int32_t code, const char *text) { throw NetCheckError(code, text); };
    host.milliseconds = [] { return s_now; };
    host.registerDvar = RegisterDvar;
    host.dvarString = DvarString;
    host.setDvar = SetDvar;
    host.isDvarModified = [](const char *name) { return s_dvars.at(name).modified; };
    host.clearDvarModified = [](const char *name) { s_dvars.at(name).modified = false; };
    host.visitDvars = [](uint16_t flags, NetDvarVisitor visitor) {
        for (const auto &[name, dvar] : s_dvars)
        {
            if (dvar.def.flags & flags)
                visitor(name.c_str(), dvar.text.c_str());
        }
    };
    host.dvarModifiedFlags = [] { return s_modifiedFlags; };
    host.clearDvarModifiedFlags = [](uint32_t flags) { s_modifiedFlags &= ~flags; };
    host.addCommand = [](const char *name, NetCommandFunction function) { s_commands[name] = function; };
    host.addCommandText = [](const char *text) { s_commandText += text; };
    host.insertCommandText = [](const char *text) { s_commandText.insert(0, text); };
    return host;
}

// ---------------------------------------------------------------------------------------------------------------------
// The network

struct BadPacket
{
    netadr_t from;
    int32_t arrival;
    std::vector<uint8_t> data;
};

struct BadNetwork
{
    bool isBad;     // loses, doubles and delays packets
    int32_t losses; // percent
    std::vector<BadPacket> toServer;
    std::vector<BadPacket> toClient;
    std::vector<std::string> toStranger; // answers to queries of a third machine
};
static BadNetwork s_network;

constexpr netadr_t SERVER_ADDRESS = {NA_IP, {10, 0, 0, 2}, 0xE803}; // port 1000
constexpr netadr_t CLIENT_ADDRESS = {NA_IP, {10, 0, 0, 3}, 0xE803};
constexpr netadr_t STRANGER_ADDRESS = {NA_IP, {10, 0, 0, 9}, 0xE803};

static void Send(std::vector<BadPacket> *queue, const netadr_t &from, std::span<const uint8_t> data)
{
    ++s_counts.packets;
    if (s_network.isBad && Chance(s_network.losses))
    {
        ++s_counts.lost;
        return;
    }
    const int32_t copies = s_network.isBad && Chance(2) ? 2 : 1;
    s_counts.doubled += copies - 1;
    for (int32_t i = 0; i < copies; ++i)
    {
        const int32_t delay = !s_network.isBad ? 0 : Chance(80) ? Random(50) : Random(160);
        queue->push_back({from, s_now + delay, {data.begin(), data.end()}});
    }
}

// The first packet that has arrived, in the order of arrival.
static bool Receive(std::vector<BadPacket> *queue, netadr_t *from, msg_t *msg)
{
    const auto first = std::min_element(queue->begin(), queue->end(),
        [](const BadPacket &a, const BadPacket &b) { return a.arrival < b.arrival; });
    if (first == queue->end() || first->arrival > s_now)
        return false;
    *from = first->from;
    memcpy(msg->data, first->data.data(), first->data.size());
    msg->cursize = static_cast<int32_t>(first->data.size());
    queue->erase(first);
    return true;
}

static bool SendToAddress(const netadr_t &to, std::span<const uint8_t> data)
{
    if (to.type == NA_BROADCAST || NET_CompareAdr(to, SERVER_ADDRESS))
        Send(&s_network.toServer, CLIENT_ADDRESS, data);
    else if (NET_CompareAdr(to, CLIENT_ADDRESS))
        Send(&s_network.toClient, SERVER_ADDRESS, data);
    else if (NET_CompareAdr(to, STRANGER_ADDRESS))
        s_network.toStranger.emplace_back(reinterpret_cast<const char *>(data.data()) + 4, data.size() - 4);
    else
        Fail("a packet to %s", NET_AdrToString(to));
    return true;
}

static void UseBadNetwork(int32_t losses)
{
    s_network = {};
    s_network.isBad = losses > 0;
    s_network.losses = losses;
    NetTransport transport;
    transport.send = SendToAddress;
    transport.sendVoice = SendToAddress;
    transport.receive = [](netadr_t *from, msg_t *msg) { return Receive(&s_network.toServer, from, msg); };
    NET_SetTransport(transport);
}

// ---------------------------------------------------------------------------------------------------------------------
// 1. The netchan

static uint8_t s_packetBuffer[MAX_MSGLEN];

static void CheckNetchan(int32_t losses, int32_t messageCount)
{
    UseBadNetwork(losses);
    struct End
    {
        netchan_t chan;
        uint8_t outgoing[MAX_MSGLEN];
        uint8_t incoming[MAX_MSGLEN];
    };
    const auto server = std::make_unique<End>();
    const auto client = std::make_unique<End>();
    Netchan_Setup(NS_SERVER, &server->chan, CLIENT_ADDRESS, server->outgoing, sizeof(server->outgoing),
        server->incoming, sizeof(server->incoming));
    Netchan_Setup(NS_CLIENT1, &client->chan, SERVER_ADDRESS, client->outgoing, sizeof(client->outgoing),
        client->incoming, sizeof(client->incoming));

    std::vector<std::vector<uint8_t>> sent(1); // by sequence, which starts at 1
    int32_t received = 0;
    int32_t lastSequence = 0;
    const auto receive = [&] {
        netadr_t from;
        msg_t msg;
        MSG_Init(&msg, s_packetBuffer, sizeof(s_packetBuffer));
        while (Receive(&s_network.toClient, &from, &msg))
        {
            if (!Netchan_Process(&client->chan, &msg))
                continue;
            const int32_t sequence = client->chan.incomingSequence;
            if (sequence <= lastSequence || sequence >= static_cast<int32_t>(sent.size()))
            {
                Fail("netchan: message %i after %i", sequence, lastSequence);
                return;
            }
            lastSequence = sequence;
            ++received;
            const std::vector<uint8_t> &expected = sent[sequence];
            if (msg.cursize - msg.readcount != static_cast<int32_t>(expected.size())
                || memcmp(msg.data + msg.readcount, expected.data(), expected.size()))
                Fail("netchan: message %i of %i bytes arrived wrong", sequence, static_cast<int32_t>(expected.size()));
        }
    };
    for (int32_t i = 0; i < messageCount; ++i)
    {
        static constexpr int32_t limits[] = {FRAGMENT_SIZE, 4 * FRAGMENT_SIZE, 20000, MAX_MSGLEN - 4};
        int32_t size = Random(limits[Random(100) ? Random(3) : 3]);
        if (Chance(10))
            size = FRAGMENT_SIZE * (1 + Random(4)) - Random(2);
        std::vector<uint8_t> message(size);
        for (uint8_t &byte : message)
            byte = static_cast<uint8_t>(s_random());
        sent.push_back(message);
        Netchan_Transmit(&server->chan, message);
        for (;;)
        {
            s_now += losses ? 60 : 10;
            receive();
            if (!server->chan.unsentFragments)
                break;
            Netchan_TransmitNextFragment(&server->chan);
        }
    }
    s_now += 1000;
    receive();
    s_counts.netchanMessages += received;
    printf("netchan, %i%% lost: %i of %i messages\n", losses, received, messageCount);
    if (!losses && received != messageCount)
        Fail("netchan: messages are missing on a good network");
    if (!received)
        Fail("netchan: no message came through");
}

// ---------------------------------------------------------------------------------------------------------------------
// Random states. Only values that come out of the encoding of their field as they went in.

static uint32_t LoadField(const void *state, const NetField &field)
{
    uint32_t value;
    memcpy(&value, static_cast<const uint8_t *>(state) + field.offset, sizeof(value));
    return value;
}

static void StoreField(void *state, const NetField &field, uint32_t value)
{
    memcpy(static_cast<uint8_t *>(state) + field.offset, &value, sizeof(value));
}

static uint32_t FloatBits(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static float RandomAngle() // a multiple of 360 / 65536
{
    return static_cast<float>(Random(32768)) * (45.0f / 8192.0f);
}

static uint32_t RandomFieldValue(int32_t bits, int32_t time)
{
    if (bits == NETF_ENTITY_CLIENT)
        bits = 5;
    const float whole = static_cast<float>(Random(4000) - 2000);
    switch (bits)
    {
    case NETF_FLOAT:
    case NETF_FLOAT_XOR:
    case NETF_FLOAT_ALWAYS:
        return FloatBits(Chance(50) ? whole : static_cast<float>(Random(2000000) - 1000000) * 0.013f);
    case NETF_HUD_COORD:
        return FloatBits(whole);
    case NETF_ORIGIN_X:
    case NETF_ORIGIN_Y:
    case NETF_ORIGIN_Z:
        return FloatBits(static_cast<float>(Random(20000) - 10000));
    case NETF_FRACTION8:
    {
        const int32_t step = Random(256);
        const float value = static_cast<float>(step / 255.0);
        return static_cast<int32_t>(value * 255.0) == step ? FloatBits(value) : 0;
    }
    case NETF_ANGLE16:
    case NETF_ANGLE16_OR_ZERO:
        return FloatBits(RandomAngle());
    case NETF_FONTSCALE: // 0 cannot be sent
        return FloatBits(static_cast<float>(Random(32) / 10.0 + 1.399999976158142));
    case NETF_COLOR:
        return s_random() & 0xF8FFFFFF; // 5 bits of the alpha are sent
    case NETF_TIME:
        return static_cast<uint32_t>(Chance(50) ? time - Random(255) : Random(time + 5000));
    case NETF_EFLAGS24:
        return s_random() & 0xFFFFFF;
    case NETF_EFLAGS32:
        return s_random();
    case NETF_GROUND_ENTITY:
        return Chance(30) ? ENTITYNUM_WORLD : Random(MAX_GENTITIES);
    case NETF_EVENT:
    case NETF_EVENT_PARM:
        return Random(256);
    default:
        break;
    }
    if (bits < 0)
    {
        const int32_t half = 1 << (-bits - 1);
        return static_cast<uint32_t>(Random(2 * half) - half);
    }
    return bits == 32 ? s_random() : s_random() & ((1u << bits) - 1);
}

static bool IsFixed(std::span<const int32_t> offsets, const NetField &field)
{
    return std::find(offsets.begin(), offsets.end(), field.offset) != offsets.end();
}

// Changes some fields. Often back to what they were at the start, so that the states do not fill up with noise.
static void ChangeFields(void *state, const void *start, std::span<const NetField> fields, int32_t count,
    std::span<const int32_t> fixedOffsets, int32_t time)
{
    for (int32_t i = 0; i < count; ++i)
    {
        const NetField &field = fields[Random(static_cast<int32_t>(fields.size()))];
        if (IsFixed(fixedOffsets, field))
            continue;
        StoreField(state, field, Chance(50) ? LoadField(start, field) : RandomFieldValue(field.bits, time));
    }
}

// The name of the first field that is not the same, or null. In a frame of the kill cam times were moved, which may
// not fit into their field.
static const char *FindDifference(
    std::span<const NetField> fields, const void *expected, const void *actual, bool onlySentBits)
{
    for (const NetField &field : fields)
    {
        uint32_t difference = LoadField(expected, field) ^ LoadField(actual, field);
        if (onlySentBits && field.bits > 0 && field.bits < 32)
            difference &= (1u << field.bits) - 1;
        if (difference)
            return field.name;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// The game

constexpr int32_t GAME_ENTITIES = 1000;
constexpr int32_t USED_ENTITIES = 120; // not more: the client's ring only has 2048 states for all of its frames
constexpr int32_t GAME_WEAPONS = 32;
constexpr int32_t PLAYER_WEAPON = 3;
constexpr int32_t HIDDEN_CLUSTER = 1;

struct CheckEntity
{
    svEntityHead_t head;
    entityState_t start;
    CMEntityClusters clusters;
};

struct ArchivedPlayer
{
    int32_t time;
    playerState_t ps;
    clientState_t cs;
};

struct CheckGame
{
    CheckEntity entities[GAME_ENTITIES];
    int32_t used[USED_ENTITIES];
    playerState_t players[STOCK_MAX_CLIENTS];
    playerState_t startPlayer;
    clientState_t clients[STOCK_MAX_CLIENTS];
    clientState_t startClient;
    int32_t archiveTime; // of the client that is no test client
    int32_t wantedArchiveTime;
    int32_t startTime;   // of the map or the restart
    int32_t connectTime; // of the client, or of the map it is in
    int32_t frameTime;   // of the last frame
    int32_t killcamTime; // of the last frame with the kill cam
    int32_t playerNum;   // that client
    int32_t commandCount; // the numbered commands
    bool isQuiet;        // no more changes
    ArchivedPlayer history[NUM_ARCHIVED_FRAMES];
    int32_t historyCount;
};
static std::unique_ptr<CheckGame> s_game;

// Both ends use them for the first user command of a message, so they must not change (MSG_SetDefaultUserCmd), or
// they are made from commandTime.
static constexpr int32_t fixedPlayerFields[] = {
    offsetof(playerState_t, commandTime), offsetof(playerState_t, origin[0]), offsetof(playerState_t, origin[1]),
    offsetof(playerState_t, origin[2]), offsetof(playerState_t, velocity[0]), offsetof(playerState_t, velocity[1]),
    offsetof(playerState_t, velocity[2]), offsetof(playerState_t, bobCycle), offsetof(playerState_t, movementDir),
    offsetof(playerState_t, weapon), offsetof(playerState_t, offHandIndex), offsetof(playerState_t, clientNum),
    offsetof(playerState_t, otherFlags), offsetof(playerState_t, viewangles[0]),
    offsetof(playerState_t, viewangles[1]), offsetof(playerState_t, viewangles[2]),
    offsetof(playerState_t, delta_angles[0]), offsetof(playerState_t, delta_angles[1]),
    offsetof(playerState_t, delta_angles[2]), offsetof(playerState_t, fWeaponPosFrac),
    offsetof(playerState_t, curPlayerType), offsetof(playerState_t, viewlocked_entNum),
    offsetof(playerState_t, weapons[0])};
constexpr uint32_t FIXED_EFLAGS = EF_PRONE | EF_CROUCHING;
constexpr uint32_t FIXED_PM_FLAGS = PMF_WALKING | PMF_SPRINTING | PMF_FROZEN;

// Where the player is at a time. The game and the client game agree, like two pmoves that run the same command.
static void PredictPlayer(int32_t time, float *origin, float *velocity, int32_t *bobCycle, int32_t *movementDir)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        origin[i] = static_cast<float>((time * (i + 3)) % 5000 - 2500) * 0.25f;
        velocity[i] = static_cast<float>((time * (i + 1)) % 640 - 320);
    }
    *bobCycle = time / 7 & 255;
    *movementDir = time / 11 % 181 - 90;
}

static void MovePlayer(playerState_t *ps, int32_t commandTime)
{
    ps->commandTime = commandTime;
    PredictPlayer(commandTime, ps->origin, ps->velocity, &ps->bobCycle, &ps->movementDir);
}

static void ChangePlayer(playerState_t *ps, int32_t time, int32_t count)
{
    const uint32_t eFlags = ps->eFlags & FIXED_EFLAGS;
    const uint32_t pmFlags = ps->pm_flags & FIXED_PM_FLAGS;
    ChangeFields(ps, &s_game->startPlayer, MSG_GetPlayerStateFields(), count, fixedPlayerFields, time);
    ps->eFlags = (ps->eFlags & ~FIXED_EFLAGS) | eFlags;
    ps->pm_flags = (ps->pm_flags & ~FIXED_PM_FLAGS) | pmFlags;

    for (int32_t i = 0; i < count; ++i)
    {
        const int32_t value = Chance(30) ? 0 : Random(32768);
        switch (Random(12))
        {
        case 0:
            ps->stats[Random(STAT_IDENT_CLIENT_NUM)] = value - 16384;
            break;
        case 1:
            ps->stats[STAT_IDENT_CLIENT_NUM] = Random(16);
            ps->stats[STAT_SPAWN_COUNT] = Random(256);
            break;
        case 2:
            ps->ammo[Random(64)] = value;
            break;
        case 3:
            ps->ammoclip[Random(MAX_WEAPONS)] = value;
            break;
        case 4:
            ps->ammoshown[Random(MAX_WEAPONS)] = value;
            break;
        case 5:
        {
            objective_t &objective = ps->objective[Random(MAX_OBJECTIVES)];
            static constexpr objective_t none{};
            objective.state = static_cast<objectiveState_t>(Random(8));
            ChangeFields(&objective, &none, MSG_GetObjectiveFields(), 3, {}, time);
            break;
        }
        case 6:
        {
            // The list ends with the first free one.
            hudelem_t *elems = Chance(50) ? ps->hud.current : ps->hud.archival;
            int32_t used = 0;
            while (used < MAX_HUDELEMS && elems[used].type != HE_TYPE_FREE)
                ++used;
            if (used && (Chance(40) || used == MAX_HUDELEMS))
            {
                elems[used - 1] = {};
                break;
            }
            hudelem_t &elem = elems[Random(used + 1)];
            static constexpr hudelem_t none{};
            ChangeFields(&elem, &none, MSG_GetHudElemFields(), 8, {}, time);
            elem.type = static_cast<he_type_t>(1 + Random(13));
            if (elem.fontScale == 0.0f)
                elem.fontScale = 1.4f;
            break;
        }
        default:
            break;
        }
    }
}

// A client state that is all 0 but for its index arrives with the index 0: "nothing changed" copies the old state, or
// zeros (ReadDeltaStruct, 0x103F0B30). A player always has a model, so this one stays.
static constexpr int32_t fixedClientFields[] = {offsetof(clientState_t, modelindex)};

static void StartPlayer(int32_t clientNum)
{
    playerState_t &ps = s_game->players[clientNum];
    ps = {};
    ps.clientNum = clientNum;
    ps.otherFlags = 4;
    ps.weapon = PLAYER_WEAPON;
    ps.offHandIndex = 9;
    ps.weapons[0] = 0xFFFFFFFF;
    ps.viewlocked_entNum = 5; // with it the view angles are always sent
    ps.viewangles[0] = 45.0f;
    ps.viewangles[1] = 90.0f;
    ps.delta_angles[0] = 22.5f;
    ps.delta_angles[1] = 11.25f;
    ps.fWeaponPosFrac = 1.0f;
    ps.curPlayerType = 1;
    ps.eFlags = EF_CROUCHING;
    ps.pm_flags = PMF_WALKING;
    MovePlayer(&ps, svs->time);
    clientState_t &cs = s_game->clients[clientNum];
    cs = {};
    cs.clientIndex = clientNum;
    cs.modelindex = 1 + clientNum;
}

// Keeps the state that went into the archive. Called before anything changes.
static void RecordArchive()
{
    if (!svs || svs->nextArchivedSnapshotFrames == s_game->historyCount)
        return;
    if (svs->nextArchivedSnapshotFrames < s_game->historyCount)
        s_game->historyCount = 0; // a new map
    if (svs->nextArchivedSnapshotFrames > s_game->historyCount)
    {
        ArchivedPlayer &archived = s_game->history[(svs->nextArchivedSnapshotFrames - 1) % NUM_ARCHIVED_FRAMES];
        archived.time = s_game->frameTime;
        archived.ps = s_game->players[s_game->playerNum];
        archived.cs = s_game->clients[s_game->playerNum];
        s_game->historyCount = svs->nextArchivedSnapshotFrames;
    }
}

static const char *FindPlayerDifference(const playerState_t &expected, const playerState_t &actual)
{
    if (const char *name = FindDifference(MSG_GetPlayerStateFields(), &expected, &actual, false))
        return name;
    if (memcmp(expected.stats, actual.stats, sizeof(expected.stats)))
        return "stats";
    if (memcmp(expected.ammo, actual.ammo, 64 * sizeof(expected.ammo[0])))
        return "ammo";
    if (memcmp(expected.ammoclip, actual.ammoclip, sizeof(expected.ammoclip)))
        return "ammoclip";
    if (memcmp(expected.ammoshown, actual.ammoshown, sizeof(expected.ammoshown)))
        return "ammoshown";
    if (memcmp(expected.objective, actual.objective, sizeof(expected.objective)))
        return "objective";
    if (memcmp(expected.hud.archival, actual.hud.archival, sizeof(expected.hud.archival)))
        return "hud.archival";
    if (memcmp(expected.hud.current, actual.hud.current, sizeof(expected.hud.current)))
        return "hud.current";
    return nullptr;
}

static void CheckArchive()
{
    const int32_t playerNum = s_game->playerNum;
    if (svs->nextArchivedSnapshotFrames < 2 || svs->clients[playerNum].state != CS_ACTIVE)
        return;
    int32_t archiveTime = 100 * (1 + Random(150));
    static playerState_t ps;
    clientState_t cs;
    const bool found = SV_GetArchivedClientInfo(playerNum, &archiveTime, &ps, &cs);
    const int32_t frame = svs->nextArchivedSnapshotFrames - archiveTime * sv_fps.Int() / 1000;
    const ArchivedPlayer &archived = s_game->history[frame % NUM_ARCHIVED_FRAMES];
    if (!found)
    {
        // The player may not have been there.
        if (archived.time > s_game->connectTime)
            Fail("archive: nothing from %i ms ago", archiveTime);
        return;
    }
    const int32_t offset = svs->time - archived.time;
    static playerState_t expected;
    expected = archived.ps;
    const auto move = [offset](int32_t *time) {
        if (*time)
            *time += offset;
    };
    for (int32_t *time : {&expected.commandTime, &expected.pm_time, &expected.foliageSoundTime, &expected.jumpTime,
             &expected.viewHeightLerpTime, &expected.shellshockTime})
        move(time);
    expected.deltaTime += offset;
    memset(expected.hud.current, 0, sizeof(expected.hud.current));
    for (hudelem_t &elem : expected.hud.archival)
    {
        if (elem.type == HE_TYPE_FREE)
            break;
        move(&elem.time);
        if (elem.fadeStartTime)
            elem.fadeStartTime = std::min(elem.fadeStartTime + offset, svs->time);
        move(&elem.scaleStartTime);
        move(&elem.moveStartTime);
    }
    const char *difference = FindPlayerDifference(expected, ps);
    if (!difference)
        difference = FindDifference(MSG_GetClientStateFields(), &archived.cs, &cs, false);
    if (difference)
    {
        Fail("archive: %s of frame %i, %i ms ago. commandTime %i, was %i at %i, now %i, %i frames, player since %i",
            difference, frame, archiveTime, ps.commandTime, archived.ps.commandTime, archived.time, svs->time,
            svs->nextArchivedSnapshotFrames, s_game->connectTime);
    }
    ++s_counts.archivedStates;
}

static void SetRandomConfigstring()
{
    // Two have long texts, which go in pieces. More would make a gamestate that no bad network lets through: it goes
    // out with one fragment in each server frame, and one that is lost loses all (as in the DLL, 0x102F39A0).
    if (Chance(4))
    {
        SV_SetConfigstring(400 + Random(2), RandomText(1000 + Random(2000)).c_str());
        return;
    }
    // Some below and some above SV_CS_FIRST_LOWERCASE.
    SV_SetConfigstring(560 + Random(200), Chance(90) ? RandomText(Random(40)).c_str() : "");
}

static void StartEntities(int32_t time)
{
    static constexpr int32_t types[] = {ET_GENERAL, ET_PLAYER_CORPSE, ET_ITEM, ET_MISSILE, ET_INVISIBLE,
        ET_SCRIPTMOVER, ET_SOUND_BLEND, ET_FX, ET_LOOP_FX, ET_PRIMARY_LIGHT, ET_PLANE, ET_ZONE_EMITTER,
        ET_EVENTS + EV_GRENADE_EXPLODE, ET_EVENTS + EV_CUSTOM_EXPLODE};
    static constexpr int32_t fixedFields[] = {offsetof(entityState_t, eType)};
    memset(s_game->entities, 0, sizeof(s_game->entities));
    for (int32_t i = 0; i < USED_ENTITIES; ++i)
    {
        const int32_t number = i < STOCK_MAX_CLIENTS ? i : 12 + i * 8 + Random(8) - 96;
        s_game->used[i] = number;
        CheckEntity &entity = s_game->entities[number];
        svEntityHead_t &head = entity.head;
        head.s.number = number;
        head.s.eType = i < STOCK_MAX_CLIENTS ? static_cast<int32_t>(ET_PLAYER) : types[Random(14)];
        ChangeFields(&head.s, &head.s, MSG_GetStateFieldListForEntityType(head.s.eType).fields, 20, fixedFields, time);
        entity.start = head.s;
        head.linked = Chance(80);
        head.inuse = 1;
        head.svFlags = Chance(10) ? SVENT_BROADCAST : Chance(5) ? SVENT_NOBASELINE : 0;
        entity.clusters.count = Chance(95) ? 1 : 0;
        entity.clusters.clusters[0] = Random(3);
        // For the archive, which has no clusters.
        head.absmin[0] = head.absmax[0] = static_cast<float>(entity.clusters.clusters[0]);
    }
}

static void ChangeEntities(int32_t time)
{
    static constexpr int32_t fixedFields[] = {offsetof(entityState_t, eType)};
    const bool changeAll = Chance(2);
    for (const int32_t number : s_game->used)
    {
        CheckEntity &entity = s_game->entities[number];
        svEntityHead_t &head = entity.head;
        if (Chance(1))
            head.linked = !head.linked;
        if (Chance(1))
            head.clientMask[0] = Chance(50) ? 1 << s_game->playerNum : 0;
        if (Chance(1))
            head.broadcastTime = Chance(50) ? time + Random(2000) : 0;
        if (Chance(1))
            head.svFlags = (head.svFlags & ~SVENT_NOCLIENT) | (Chance(50) ? SVENT_NOCLIENT : 0);
        if (changeAll || Chance(8))
        {
            ChangeFields(&head.s, &entity.start, MSG_GetStateFieldListForEntityType(head.s.eType).fields,
                1 + Random(5), fixedFields, time);
        }
    }
}

static void GameInit(int32_t levelTime, int32_t, bool restart, bool)
{
    s_game->startTime = levelTime;
    s_game->archiveTime = 0;
    SV_LocateGameData(&s_game->entities[0].head, GAME_ENTITIES, sizeof(CheckEntity));
    if (restart)
        return;
    SV_SetConfigstring(CS_MAPCENTER, "120 -340 56");
    for (int32_t i = 0; i < 100; ++i)
        SetRandomConfigstring();
    StartEntities(levelTime);
}

// With 128 commands that have no answer the server drops a client (0x102F99B0). On the bad network the gamestate can
// take longer than the game here would need for that.
static bool IsPlayerBehind()
{
    const client_t &client = svs->clients[s_game->playerNum];
    return client.reliableSequence - client.reliableAcknowledge > MAX_RELIABLE_COMMANDS / 2;
}

static void GameRunFrame(int32_t levelTime)
{
    RecordArchive();
    s_game->frameTime = levelTime;
    ++s_counts.serverFrames;
    if (sv.state != SS_GAME)
        return;
    CheckArchive();
    if (!s_game->isQuiet)
    {
        ChangeEntities(levelTime);
        for (int32_t i = 0; i < STOCK_MAX_CLIENTS; ++i)
        {
            if (svs->clients[i].state < CS_CONNECTED)
                continue;
            ChangePlayer(&s_game->players[i], levelTime, 1 + Random(8));
            if (Chance(5))
            {
                ChangeFields(&s_game->clients[i], &s_game->startClient, MSG_GetClientStateFields(), 3,
                    fixedClientFields, levelTime);
            }
        }
        if (Chance(20) && !IsPlayerBehind())
            SetRandomConfigstring();
        // Now and then the kill cam.
        if (!s_game->wantedArchiveTime && Chance(1))
            s_game->wantedArchiveTime = 1000 + Random(4000);
        else if (s_game->wantedArchiveTime && Chance(5))
            s_game->wantedArchiveTime = 0;
    }
    s_game->archiveTime = s_game->isQuiet ? 0 : s_game->wantedArchiveTime;
    if (s_game->archiveTime)
        s_game->killcamTime = levelTime;

    // Numbered commands show whether one is missing.
    if (svs->clients[s_game->playerNum].state >= CS_CLIENTLOADING && !IsPlayerBehind() && Chance(60))
    {
        for (int32_t count = 1 + Random(3); count > 0; --count)
        {
            char text[256];
            Net_Sprintf(text, "h %i %s", ++s_game->commandCount, RandomText(Random(150)).c_str());
            SV_GameSendServerCommand(s_game->playerNum, SV_CMD_RELIABLE, text);
        }
        if (Chance(20))
            SV_GameSendServerCommand(-1, SV_CMD_CAN_IGNORE, ("e \"" + RandomText(20) + "\"").c_str());
    }
}

static const char *GameClientConnect(int32_t clientNum, uint16_t)
{
    RecordArchive();
    if (svs->clients[clientNum].netchan.remoteAddress.type != NA_BOT)
    {
        s_game->playerNum = clientNum;
        s_game->connectTime = svs->time;
    }
    StartPlayer(clientNum);
    return nullptr;
}

// Every command the client makes, by time. More than one can have the same.
static std::deque<usercmd_t> s_madeCommands;

static bool IsSameCommand(const usercmd_t &made, const usercmd_t &received)
{
    const auto sign = [](int32_t move) { return move > 10 ? 127 : move < -10 ? -127 : 0; };
    const bool isAnalog = msg_protocolVersion == PROTOCOL_CONSOLATION;
    const bool isSameMove = isAnalog ? made.forwardmove == received.forwardmove && made.rightmove == received.rightmove
                                     : sign(made.forwardmove) == received.forwardmove && sign(made.rightmove) == received.rightmove;
    if (made.serverTime != received.serverTime || made.buttons != received.buttons
        || made.weapon != received.weapon || made.offHandIndex != received.offHandIndex
        || memcmp(made.angles, received.angles, sizeof(made.angles)) || !isSameMove
        || made.playerType != received.playerType)
        return false;
    return !(made.buttons & BUTTON_MELEE)
        || (made.meleeChargeYaw == received.meleeChargeYaw && made.meleeChargeDist == received.meleeChargeDist);
}

static void GameClientThink(int32_t clientNum)
{
    RecordArchive();
    if (clientNum != s_game->playerNum)
        return;
    usercmd_t cmd;
    SV_GetUsercmd(clientNum, &cmd);
    MovePlayer(&s_game->players[clientNum], cmd.serverTime);
    ++s_counts.userCommands;
    const usercmd_t *sameTime = nullptr;
    for (const usercmd_t &made : s_madeCommands)
    {
        if (IsSameCommand(made, cmd))
            return;
        if (made.serverTime == cmd.serverTime)
            sameTime = &made;
    }
    if (!sameTime)
    {
        Fail("user command for %i that the client did not make", cmd.serverTime);
        return;
    }
    Fail("user command for %i: buttons %x %x weapon %i %i offhand %i %i angles %i %i %i, %i %i %i move %i %i, %i %i "
         "type %i %i melee %f %f, %i %i",
        cmd.serverTime, sameTime->buttons, cmd.buttons, sameTime->weapon, cmd.weapon, sameTime->offHandIndex,
        cmd.offHandIndex, sameTime->angles[0], sameTime->angles[1], sameTime->angles[2], cmd.angles[0], cmd.angles[1],
        cmd.angles[2], sameTime->forwardmove, sameTime->rightmove, cmd.forwardmove, cmd.rightmove,
        sameTime->playerType, cmd.playerType, sameTime->meleeChargeYaw, cmd.meleeChargeYaw,
        sameTime->meleeChargeDist, cmd.meleeChargeDist);
}

static SVGame MakeServerGame()
{
    SVGame game;
    game.init = GameInit;
    game.shutdown = [](bool) {};
    game.runFrame = GameRunFrame;
    game.clientConnect = GameClientConnect;
    game.clientBegin = [](int32_t clientNum) {
        RecordArchive();
        MovePlayer(&s_game->players[clientNum], svs->time);
    };
    game.clientDisconnect = [](int32_t) {};
    game.clientUserinfoChanged = [](int32_t) {};
    game.clientCommand = [](int32_t, const NetArgs &) {};
    game.consoleCommand = [](const NetArgs &) { return false; };
    game.clientThink = GameClientThink;
    game.setLastServerTime = [](int32_t, int32_t) {};
    game.entityClusters = [](int32_t number) -> const CMEntityClusters & { return s_game->entities[number].clusters; };
    game.playerState = [](int32_t clientNum) { return &s_game->players[clientNum]; };
    game.clientState = [](int32_t clientNum) { return &s_game->clients[clientNum]; };
    game.getArchiveTime = [](int32_t clientNum) {
        return clientNum == s_game->playerNum ? s_game->archiveTime : 0;
    };
    game.setArchiveTime = [](int32_t clientNum, int32_t time) {
        if (clientNum == s_game->playerNum)
            s_game->archiveTime = time;
    };
    game.clientScore = [](int32_t clientNum) { return 10 * clientNum; };
    game.weaponCount = [] { return GAME_WEAPONS; };
    game.setPerk = [](int32_t, const char *) {};
    game.notifySwamped = [] { Fail("the server thinks it is swamped"); };
    game.fogOpaqueDistSqrd = [] { return FLT_MAX; };
    game.parseGameTypeList = [] {};
    game.isValidGameType = [](const char *name) { return !strcmp(name, "dm") || !strcmp(name, "war"); };
    game.randomGameType = [] { return "dm"; };
    game.savePersist = [] { return false; };
    game.clearSavePersist = [] {};
    game.initScriptPers = [](int32_t clientNum, uint16_t *id) { *id = static_cast<uint16_t>(clientNum + 1); };
    game.freeScriptPers = [](uint16_t *id) { *id = 0; };
    game.writeDestructibles = [](msg_t *msg) { MSG_WriteLong(msg, 0x12345678); };
    return game;
}

static SVWorld MakeWorld()
{
    SVWorld world;
    world.load = [](const char *, uint32_t *checksum) { *checksum = 0xABCD1234; };
    world.pointCluster = [](const float *) { return 0; };
    world.clusterPVS = [](int32_t) {
        static constexpr uint8_t visible[8] = {static_cast<uint8_t>(~(1 << HIDDEN_CLUSTER))};
        return static_cast<const uint8_t *>(visible);
    };
    world.isBoxInPVS = [](const float *absmin, const float *, const uint8_t *pvs) {
        const int32_t cluster = static_cast<int32_t>(absmin[0]);
        return (pvs[cluster >> 3] >> (cluster & 7) & 1) != 0;
    };
    return world;
}

static bool s_isLocalGame; // the client is the server's own

static SVEngine MakeServerEngine()
{
    SVEngine engine;
    engine.syncThreads = [] {};
    engine.loadLoadScreenZone = [](const char *) {};
    engine.initLoad = [](const char *, const char *) {};
    engine.syncZones = [] {};
    engine.clientMapLoading = [] {
        if (s_isLocalGame)
            CL_MapLoading();
    };
    engine.clientShutdownAll = CL_ShutdownCGame;
    engine.restart = [] {};
    engine.clientStartHunkUsers = [] {};
    engine.loadMapZone = [](const char *) {};
    engine.loadIngameMenus = [] {};
    engine.clientDisconnect = [] {
        if (s_isLocalGame)
            CL_Disconnect();
    };
    engine.shutdownInternal = [](const char *reason) { throw NetCheckError(NET_ERR_DROP, reason); };
    engine.sleep = [](int32_t milliseconds) { s_now += milliseconds; };
    engine.partySlot = [](const netadr_t &) { return -1; };
    engine.isPartyHost = [] { return false; };
    engine.partyClientJoined = [](int32_t, const netadr_t &, uint64_t, const char *, const char *, int32_t) {};
    engine.partyClientLeft = [](int32_t) {};
    engine.serverStopped = [] {};
    return engine;
}

// ---------------------------------------------------------------------------------------------------------------------
// The client game

struct CheckClientGame
{
    int32_t lastServerCommand;
    int32_t lastSnapshot;    // that was compared
    int32_t expectedCommand; // the next numbered one, 0: any
    int32_t lastMadeCommand;
    uint32_t extraButtons;
    playerState_t predicted;
    bool destructiblesRead;
};
static CheckClientGame s_clientGame;
static uint8_t s_stats[STATS_BYTES];

static CLGame MakeClientGame()
{
    CLGame game;
    game.init = [](int32_t, int32_t serverCommandSequence, int32_t) {
        s_clientGame.lastServerCommand = serverCommandSequence;
        s_clientGame.destructiblesRead = false;
    };
    game.shutdown = [] {};
    game.time = [] { return cl->serverTime; };
    game.buttonsBlockedUntil = [] { return 0; };
    game.predictedPlayerState = [] { return static_cast<const playerState_t *>(&s_clientGame.predicted); };
    game.canUseAltScope = [] { return false; };
    game.setAltScope = [](bool) {};
    game.isAltScope = [] { return false; };
    game.isDrivingVehicle = [] { return false; };
    game.vehicleViewAngles = [](float *, float *) {};
    game.updateWeaponMenu = [](int32_t *) {};
    game.openWeaponMenu = [] {};
    game.closeWeaponMenu = [](bool) {};
    game.blockWeaponSelection = [](int32_t) {};
    game.readDestructibles = [](msg_t *msg) {
        s_clientGame.destructiblesRead = MSG_ReadLong(msg) == 0x12345678;
        if (!s_clientGame.destructiblesRead)
            Fail("the end of the gamestate is wrong");
    };
    return game;
}

static CLEngine MakeClientEngine()
{
    CLEngine engine;
    engine.frameTime = [] { return s_now; };
    engine.updateMouse = [] {};
    engine.timescale = [] { return 1.0f; };
    engine.getKeyCatchers = [] { return 0; };
    engine.setKeyCatchers = [](int32_t) {};
    engine.updateAim = [](CLAimAssist *aim) {
        // Never 0 with the button: the DLL does not send a melee value of 0 that comes after one without the button.
        if (!((aim->buttons | s_clientGame.extraButtons) & BUTTON_MELEE))
            return;
        aim->meleeChargeYaw = static_cast<float>(1 + Random(32000)) * (45.0f / 8192.0f);
        aim->meleeChargeDist = static_cast<uint8_t>(1 + Random(255));
    };
    engine.addGamepadMove = [](usercmd_t *cmd, float *, float) {
        static int8_t move[2]; // sticks: often held, often moved a little
        if (msg_protocolVersion != PROTOCOL_CONSOLATION)
            return;
        if (Chance(30))
            move[Random(2)] = static_cast<int8_t>(Chance(30) ? 0 : Random(255) - 127);
        cmd->forwardmove = move[0];
        cmd->rightmove = move[1];
    };
    engine.isGamepadInUse = [] { return false; };
    engine.timeNudged = [](int32_t) {};
    engine.timeJumped = [] {};
    engine.clearMessages = [] {};
    engine.stopSounds = [] {};
    engine.fadeOutSounds = [] {};
    engine.closeMenus = [] {};
    engine.openScoreboard = [](bool) {};
    engine.updateScreen = [] {};
    engine.loadLoadScreen = [](const char *, const char *) {};
    engine.mapDisplayName = [](const char *map) { return map; };
    engine.setMap = [](const char *, const char *) {};
    engine.restartForMap = [] {};
    engine.loadMapZone = [](const char *) {};
    engine.localize = [](const char *reference) { return reference; };
    engine.stopParty = [] {};
    engine.partyPacket = [](const netadr_t &, const NetArgs &, msg_t *) { return false; };
    engine.incomingVoice = [](int32_t, const uint8_t (&)[10]) {};
    engine.shouldSendVoice = [](int32_t) { return true; };
    engine.isMuted = [](int32_t) { return false; };
    engine.playerStats = [] { return static_cast<const uint8_t *>(s_stats); };
    return engine;
}

// After a gap of more than 500 ms the client sets its clock to the newest snapshot, which can be a step back
// (0x103027E0). Its next commands then have times it already used. When the server leaves the predicted fields out for a
// command from before the step, the client looks for its prediction from the newest one back and takes the first that is
// not later (0x1030C590): one from after the step, not the right one. This is the DLL's behaviour, for one snapshot.
// True only when exactly that has happened.
static bool IsPredictionFromAfterClockStep(const playerState_t &expected, const playerState_t &actual)
{
    static playerState_t repaired;
    repaired = actual;
    memcpy(repaired.origin, expected.origin, sizeof(repaired.origin));
    memcpy(repaired.velocity, expected.velocity, sizeof(repaired.velocity));
    repaired.bobCycle = expected.bobCycle;
    repaired.movementDir = expected.movementDir;
    if (FindPlayerDifference(expected, repaired))
        return false;

    const ClientPredictedState_t *used = nullptr;
    for (int32_t i = 1; i <= PREDICTION_COUNT; ++i)
    {
        const ClientPredictedState_t &prediction =
            cl->predictions[(cl->predictionIndex + PREDICTION_COUNT - i) % PREDICTION_COUNT];
        if (!used && prediction.serverTime <= expected.commandTime)
        {
            if (prediction.serverTime == expected.commandTime
                || memcmp(prediction.origin, actual.origin, sizeof(actual.origin)))
                return false;
            used = &prediction;
        }
        else if (used && prediction.serverTime == expected.commandTime)
        {
            if (++s_counts.oldPredictions <= 5)
            {
                printf("at %i ms: prediction for %i instead of the older one for %i, after a step back of the clock\n",
                    s_now, used->serverTime, expected.commandTime);
            }
            return !memcmp(prediction.origin, expected.origin, sizeof(expected.origin));
        }
    }
    return false;
}

// Against the frame the server still has for this message.
static void CompareSnapshot(const clSnapshot_t &snap)
{
    const clientSnapshot_t &frame = svs->clients[clc->clientNum].frames[snap.messageNum & (PACKET_BACKUP - 1)];
    if (snap.serverTime <= s_game->startTime)
    {
        ++s_counts.oldSnapshots;
        return;
    }
    if (frame.serverTime != snap.serverTime)
    {
        Fail("snapshot %i: time %i instead of %i", snap.messageNum, snap.serverTime, frame.serverTime);
        return;
    }
    ++s_counts.snapshots;
    s_counts.deltaSnapshots += snap.deltaNum > 0;
    const bool isKillcam = snap.serverTime <= s_game->killcamTime;
    s_counts.killcamSnapshots += isKillcam;

    const char *playerDifference = FindPlayerDifference(frame.ps, snap.ps);
    if (playerDifference && !IsPredictionFromAfterClockStep(frame.ps, snap.ps))
    {
        Fail("snapshot %i (delta %i): player state %s. commandTime %i %i, origin %f %f, client time %i",
            snap.messageNum, snap.deltaNum, playerDifference, frame.ps.commandTime, snap.ps.commandTime,
            frame.ps.origin[0], snap.ps.origin[0], cl->serverTime);
        for (int32_t i = 12; i >= 1; --i)
        {
            const ClientPredictedState_t &prediction =
                cl->predictions[(cl->predictionIndex + PREDICTION_COUNT - i) % PREDICTION_COUNT];
            printf("    prediction for %i: %f\n", prediction.serverTime, prediction.origin[0]);
        }
    }
    if (frame.num_entities != snap.numEntities || frame.num_clients != snap.numClients)
    {
        Fail("snapshot %i: %i entities and %i clients instead of %i and %i", snap.messageNum, snap.numEntities,
            snap.numClients, frame.num_entities, frame.num_clients);
        return;
    }
    if (cl->parseEntitiesNum - snap.parseEntitiesNum > MAX_PARSE_ENTITIES)
        return;
    for (int32_t i = 0; i < snap.numEntities; ++i)
    {
        const entityState_t &expected = svs->snapshotEntities[(frame.first_entity + i) % svs->numSnapshotEntities];
        const entityState_t &actual = cl->parseEntities[(snap.parseEntitiesNum + i) & (MAX_PARSE_ENTITIES - 1)];
        ++s_counts.entities;
        if (expected.number != actual.number || expected.eType != actual.eType)
        {
            Fail("snapshot %i: entity %i type %i instead of %i type %i", snap.messageNum, actual.number, actual.eType,
                expected.number, expected.eType);
            return;
        }
        if (const char *difference = FindDifference(
                MSG_GetStateFieldListForEntityType(expected.eType).fields, &expected, &actual, isKillcam))
        {
            Fail("snapshot %i (delta %i): entity %i type %i %s", snap.messageNum, snap.deltaNum, expected.number,
                expected.eType, difference);
        }
    }
    for (int32_t i = 0; i < snap.numClients; ++i)
    {
        const clientState_t &expected = svs->snapshotClients[(frame.first_client + i) % svs->numSnapshotClients];
        const clientState_t &actual = cl->parseClients[(snap.parseClientsNum + i) & (MAX_PARSE_CLIENTS - 1)];
        ++s_counts.clients;
        const char *difference = expected.clientIndex != actual.clientIndex
            ? "clientIndex"
            : FindDifference(MSG_GetClientStateFields(), &expected, &actual, false);
        if (difference)
            Fail("snapshot %i: client %i %s", snap.messageNum, expected.clientIndex, difference);
    }
}

static void CompareNewSnapshots()
{
    if (!SV_IsRunning() || !cl->snap.valid)
        return;
    const int32_t newest = cl->snap.messageNum;
    for (int32_t number = std::max(s_clientGame.lastSnapshot + 1, newest - PACKET_BACKUP + 1); number <= newest;
         ++number)
    {
        const clSnapshot_t &snap = cl->snapshots[number & (PACKET_BACKUP - 1)];
        if (snap.valid && snap.messageNum == number)
            CompareSnapshot(snap);
    }
    s_clientGame.lastSnapshot = newest;
}

static void CompareConfigstrings()
{
    ++s_counts.configstringChecks;
    for (int32_t i = 0; i < MAX_CONFIGSTRINGS; ++i)
    {
        const char *expected = SV_GetConfigstringConst(i);
        const char *actual = CL_GetConfigString(i);
        // The server keeps the later ones in lower case, but sends a new value as it was given.
        const bool same = i < SV_CS_FIRST_LOWERCASE ? !strcmp(expected, actual) : !Net_StrICmp(expected, actual);
        if (!same)
        {
            Fail("configstring %i is '%.60s' instead of '%.60s'", i, actual, expected);
            return;
        }
    }
}

static void RunServerCommands()
{
    while (s_clientGame.lastServerCommand < cl->snap.serverCommandNum)
    {
        const int32_t number = ++s_clientGame.lastServerCommand;
        if (SV_IsRunning())
        {
            const client_t &client = svs->clients[clc->clientNum];
            const int32_t slot = number & (MAX_RELIABLE_COMMANDS - 1);
            if (client.reliableSequence - number < MAX_RELIABLE_COMMANDS
                && strcmp(client.reliableCommandInfo[slot].cmd, clc->serverCommands[slot]))
            {
                Fail("server command %i is '%.60s' instead of '%.60s'", number, clc->serverCommands[slot],
                    client.reliableCommandInfo[slot].cmd);
            }
        }
        ++s_counts.serverCommands;
        if (!CL_CGameNeedsServerCommand(number))
            continue;
        const NetArgs &args = CL_GetServerCommandArgs();
        if (strcmp(args[0], "h"))
            continue;
        const int32_t count = args.Int(1);
        if (s_clientGame.expectedCommand && count != s_clientGame.expectedCommand)
            Fail("numbered command %i instead of %i", count, s_clientGame.expectedCommand);
        s_clientGame.expectedCommand = count + 1;
    }
    if (SV_IsRunning() && svs->clients[clc->clientNum].reliableSequence == s_clientGame.lastServerCommand)
        CompareConfigstrings();
}

static void RememberNewCommand()
{
    if (cl->cmdNumber == s_clientGame.lastMadeCommand)
        return;
    s_clientGame.lastMadeCommand = cl->cmdNumber;
    const usercmd_t &made = cl->cmds[cl->cmdNumber & (CMD_BACKUP - 1)];
    if (!s_madeCommands.empty() && made.serverTime && made.serverTime < s_madeCommands.back().serverTime)
        ++s_counts.clockStepsBack;
    s_madeCommands.push_back(made);
    if (s_madeCommands.size() > 400)
        s_madeCommands.pop_front();
}

static void PressRandomKeys()
{
    static constexpr const char *keys[] = {"forward", "back", "moveleft", "moveright", "attack", "speed"};
    static bool pressed[std::size(keys)];
    if (!Chance(15))
        return;
    const int32_t key = Random(static_cast<int32_t>(std::size(keys)));
    pressed[key] = !pressed[key];
    s_commandText += std::string(pressed[key] ? "+" : "-") + keys[key] + "\n";
}

static void ClientGameFrame()
{
    if (clc->state != CA_ACTIVE)
        return;
    RunServerCommands();
    PressRandomKeys();
    RunCommands();

    CL_SetUserCmdWeapons(1 + Random(GAME_WEAPONS - 1), Chance(80) ? 9 : 1 + Random(GAME_WEAPONS - 1));
    for (int32_t axis = 0; axis < 3; ++axis)
    {
        if (Chance(60))
            CL_SetViewAngle(axis, static_cast<float>(Random(36000) - 18000) * 0.01f);
    }
    s_clientGame.extraButtons = Chance(20) ? s_random() & 0x7FFFFFFF : 0;
    CL_SetExtraButtons(s_clientGame.extraButtons);
    CL_CreateGameCommand();
    RememberNewCommand();
    s_clientGame.extraButtons = 0;

    usercmd_t cmd;
    if (!CL_GetUserCmd(CL_GetCurrentCmdNumber(), &cmd))
        Fail("the newest user command is not there");
    float origin[3];
    float velocity[3];
    int32_t bobCycle;
    int32_t movementDir;
    PredictPlayer(cmd.serverTime, origin, velocity, &bobCycle, &movementDir);
    CL_SetUserCmdOrigin(origin, velocity, bobCycle, movementDir, cmd.serverTime);
    if (Chance(1))
        CL_AddReliableCommand(("say " + RandomText(30)).c_str());
}

// ---------------------------------------------------------------------------------------------------------------------
// The frame loop

constexpr int32_t STEP_MSEC = 25;

static void ReceiveClientPackets()
{
    if (s_isLocalGame)
    {
        CL_PacketEventLoop();
        CompareNewSnapshots();
        return;
    }
    // The server of this program would read the client's socket.
    netadr_t from;
    msg_t msg;
    MSG_Init(&msg, s_packetBuffer, sizeof(s_packetBuffer));
    while (Receive(&s_network.toClient, &from, &msg))
    {
        CL_PacketEvent(from, &msg, s_now);
        CompareNewSnapshots();
    }
}

static void Step()
{
    s_now += STEP_MSEC;
    CL_RunOncePerFrame(STEP_MSEC);
    RunCommands();
    SV_Frame(STEP_MSEC);
    ReceiveClientPackets();
    CL_Frame(STEP_MSEC);
    RememberNewCommand();
    ClientGameFrame();
    CL_EndGameFrame();
}

static void RunSeconds(int32_t seconds)
{
    for (int32_t i = 0; i < seconds * 1000 / STEP_MSEC; ++i)
        Step();
}

static void WaitForState(connstate_t state, int32_t seconds, const char *what)
{
    const int32_t start = s_now;
    while (clc->state != state)
    {
        if (s_now - start > seconds * 1000)
            throw std::runtime_error(std::string(what) + ": still in state " + std::to_string(clc->state));
        Step();
    }
    // The netchan keeps the length of the last message that was cut into fragments.
    printf("%s: %i ms, last long message %i bytes\n", what, s_now - start,
        svs->clients[clc->clientNum].netchan.unsentLength);
}

// The message about a new map can be lost. Then the client plays on in the old one until the gamestate comes.
static void WaitForMap(const char *map, int32_t seconds)
{
    const int32_t start = s_now;
    const auto isThere = [map] {
        return clc->state == CA_ACTIVE && svs->clients[clc->clientNum].state == CS_ACTIVE
            && !strcmp(Info_ValueForKey(CL_GetConfigString(SV_CS_SERVERINFO), "mapname"), map);
    };
    while (!isThere())
    {
        if (s_now - start > seconds * 1000)
            throw std::runtime_error(std::string(map) + ": still in state " + std::to_string(clc->state));
        Step();
    }
    printf("in %s after %i ms\n", map, s_now - start);
}

static void CheckConnection()
{
    const client_t &client = svs->clients[clc->clientNum];
    if (memcmp(client.stats, s_stats, sizeof(s_stats)))
        Fail("the server has other stats");
    if (strcmp(client.name, "Checker"))
        Fail("the server knows the client as '%s'", client.name);
    if (!s_clientGame.destructiblesRead)
        Fail("the gamestate was not read to its end");
    if (s_game->playerNum != clc->clientNum)
        Fail("client number %i instead of %i", clc->clientNum, s_game->playerNum);
}

static void AddTestClients(int32_t count)
{
    for (int32_t i = 0; i < count; ++i)
    {
        if (SV_AddTestClient() < 0)
            Fail("no place for a test client");
    }
}

static void Restart()
{
    printf("restart\n");
    SV_MapRestart(true);
    RunSeconds(5);
    if (clc->state != CA_ACTIVE)
        Fail("not in the game after a restart");
    if (cl->serverId != sv_serverId_value)
        Fail("server id %i instead of %i after a restart", cl->serverId, sv_serverId_value);
}

// ---------------------------------------------------------------------------------------------------------------------
// 2. A local game

static void CheckLocalGame()
{
    printf("--- local game\n");
    NET_SetTransport({});
    s_isLocalGame = true;
    SV_SpawnServer("mp_check1", false);
    WaitForState(CA_ACTIVE, 30, "local connect");
    CheckConnection();
    if (!SV_IsLocalClient(clc->clientNum) || clc->clientNum)
        Fail("the local client is number %i", clc->clientNum);
    AddTestClients(3);
    RunSeconds(50);
    Restart();
    RunSeconds(20);

    printf("next map\n");
    SV_SpawnServer("mp_check2", false);
    if (clc->state != CA_CONNECTED)
        Fail("state %i after a map change", clc->state);
    WaitForMap("mp_check2", 30);
    CheckConnection();
    RunSeconds(40);

    SV_Shutdown("EXE_SERVERQUIT");
    if (clc->state != CA_DISCONNECTED || SV_IsRunning())
        Fail("the local game did not end");
}

// ---------------------------------------------------------------------------------------------------------------------
// 3. The bad network

// What CL_ConnectToServer does, without the end of this program's own server.
static void StartConnecting()
{
    s_clientGame.expectedCommand = 0;
    s_clientGame.lastSnapshot = 0;
    s_clientGame.lastMadeCommand = 0;
    cls.invited = false;
    Net_StrCpy(cls.servername, NET_AdrToString(SERVER_ADDRESS));
    clc->serverAddress = SERVER_ADDRESS;
    clc->connectTime = -99999;
    clc->connectPacketCount = 0;
    clc->state = CA_CHALLENGING;
}

static void SendFromStranger(const char *text)
{
    msg_t msg;
    MSG_Init(&msg, s_packetBuffer, sizeof(s_packetBuffer));
    MSG_WriteLong(&msg, -1);
    MSG_WriteData(&msg, text, static_cast<int32_t>(strlen(text)));
    SV_PacketEvent(STRANGER_ADDRESS, &msg);
}

static void CheckQueries()
{
    s_network.toStranger.clear();
    SendFromStranger("getinfo abc");
    SendFromStranger("getstatus xyz");
    if (s_network.toStranger.size() != 2)
    {
        Fail("%i answers to two queries", static_cast<int32_t>(s_network.toStranger.size()));
        return;
    }
    const std::string &info = s_network.toStranger[0];
    const std::string &status = s_network.toStranger[1];
    const auto expect = [](const std::string &text, const char *key, const char *value) {
        const size_t line = text.find('\n');
        const std::string pairs = line == std::string::npos ? "" : text.substr(line + 1);
        const std::string first = pairs.substr(0, pairs.find('\n'));
        if (strcmp(Info_ValueForKey(first.c_str(), key), value))
            Fail("%s is '%s' instead of '%s' in: %.200s", key, Info_ValueForKey(first.c_str(), key), value, text.c_str());
    };
    if (info.rfind("infoResponse\n", 0) || status.rfind("statusResponse\n", 0))
        Fail("the answers are '%.20s' and '%.20s'", info.c_str(), status.c_str());
    expect(info, "challenge", "abc");
    expect(info, "protocol", std::to_string(msg_protocolVersion).c_str());
    expect(info, "mapname", sv_mapname.String());
    expect(info, "gametype", "dm");
    expect(status, "challenge", "xyz");
    expect(status, "mapname", sv_mapname.String());
    if (status.find("\"Checker\"") == std::string::npos)
        Fail("the player is not in the status");
}

static void CheckServerList()
{
    CL_FindLocalServers();
    RunSeconds(1);
    if (CL_GetServerCount() != 1)
    {
        Fail("%i local servers", CL_GetServerCount());
        return;
    }
    const CLServerInfo &server = *CL_GetServer(0);
    if (!NET_CompareAdr(server.adr, SERVER_ADDRESS) || strcmp(server.mapName, sv_mapname.String())
        || server.nonce != Net_GetSessionNonce()
        || memcmp(&server.session.id, &Net_GetSession().id, sizeof(server.session.id))
        || memcmp(&server.session.key, &Net_GetSession().key, sizeof(server.session.key)))
        Fail("the server list has a wrong server: %s %s", NET_AdrToString(server.adr), server.mapName);
}

static void CheckRemoteGame(int32_t frames)
{
    printf("--- bad network\n");
    UseBadNetwork(5);
    s_isLocalGame = false;
    s_madeCommands.clear();
    SV_SpawnServer("mp_check1", false);
    StartConnecting();
    WaitForState(CA_ACTIVE, 300, "connect");
    CheckConnection();
    AddTestClients(4);
    CheckQueries();
    CheckServerList();

    const int32_t seconds = frames / 10; // sv_fps is 10
    RunSeconds(seconds / 5);
    Restart();
    RunSeconds(seconds / 5);

    printf("disconnect\n");
    const int32_t clientNum = clc->clientNum;
    CL_Disconnect();
    // Without a server in this program the next gamestate would do this (CL_DownloadsComplete).
    CL_ShutdownCGame();
    if (clc->state != CA_DISCONNECTED)
        Fail("state %i after a disconnect", clc->state);
    RunSeconds(5);
    if (svs->clients[clientNum].state != CS_FREE)
        Fail("the server still has the client that left, in state %i", svs->clients[clientNum].state);
    StartConnecting();
    WaitForState(CA_ACTIVE, 300, "connect again");
    CheckConnection();
    RunSeconds(seconds / 5);

    printf("next map\n");
    SV_SpawnServer("mp_check2", false);
    WaitForMap("mp_check2", 300);
    CheckConnection();
    RunSeconds(seconds / 5);

    printf("with a rate\n");
    SetDvar("systemlink", "0");
    SetDvar("rate", "25000");
    RunSeconds(5);
    if (svs->clients[clc->clientNum].rate != 25000)
        Fail("the server has the rate %i", svs->clients[clc->clientNum].rate);
    RunSeconds(seconds / 5);

    printf("shutdown\n");
    s_game->isQuiet = true; // so that the last message is not cut into pieces
    s_network.isBad = false;
    RunSeconds(5);
    SV_Shutdown("EXE_SERVERQUIT");
    try
    {
        RunSeconds(5);
        Fail("the client does not know that the server is gone, it is in state %i", clc->state);
    }
    catch (const NetCheckError &error)
    {
        printf("the client: %s (%i)\n", error.what(), error.code);
        if (error.code != NET_ERR_SERVERDISCONNECT)
            Fail("the wrong kind of error");
    }
}

// ---------------------------------------------------------------------------------------------------------------------

static void Initialize()
{
    s_game = std::make_unique<CheckGame>();
    Net_SetHost(MakeHost());
    NetIdentity identity = {};
    identity.xuid = 0xE000123456789ABC;
    identity.address.ip[0] = 10;
    identity.address.ip[3] = 3;
    identity.address.portOnline = NET_SwapPort(NET_GAME_PORT);
    identity.address.machineId[2] = 77;
    identity.address.xuid = identity.xuid;
    identity.natType = 1;
    Net_StrCpy(identity.name, "Checker");
    Net_SetIdentity(identity);
    for (uint8_t &byte : s_stats)
        byte = static_cast<uint8_t>(s_random());

    Netchan_Init();
    SV_SetGame(MakeServerGame());
    SV_SetWorld(MakeWorld());
    SV_SetEngine(MakeServerEngine());
    CL_SetGame(MakeClientGame());
    CL_SetEngine(MakeClientEngine());
    SV_Init();
    CL_InitDvars();
    CL_Init();
}

// A server on a real port of this computer, for other programs to ask. Nothing outside this computer reaches it.
static void Listen(int32_t port, int32_t seconds)
{
    SetDvar("net_ip", "127.0.0.1");
    SetDvar("net_port", std::to_string(port).c_str());
    if (!NET_Init())
        throw std::runtime_error("no socket");
    s_isLocalGame = true;
    SV_SpawnServer("mp_check1", false);
    printf("port %i, protocol %i\n", NET_GamePort(), msg_protocolVersion);
    fflush(stdout);
    for (int32_t i = 0; i < seconds * 1000 / STEP_MSEC; ++i)
    {
        Step();
        std::this_thread::sleep_for(std::chrono::milliseconds(STEP_MSEC));
    }
    SV_Shutdown("EXE_SERVERQUIT");
    NET_Shutdown();
}

static void PrintConnection()
{
    printf("the run ended early. Client: state %i, message %i, server command %i, last packet %i ms ago\n",
        static_cast<int32_t>(clc->state), clc->serverMessageSequence, clc->serverCommandSequence,
        cls.realtime - clc->lastPacketTime);
    if (!svs)
        return;
    const client_t &client = svs->clients[s_game->playerNum];
    printf("last long message %i bytes, sent up to %i\n", client.netchan.unsentLength,
        client.netchan.unsentFragmentStart);
    printf("server: client %i, state %i, message %i, answered %i, gamestate %i, commands %i, answered %i, drop reason %s\n",
        s_game->playerNum, static_cast<int32_t>(client.state), client.netchan.outgoingSequence,
        client.messageAcknowledge, client.gamestateMessageNum, client.reliableSequence, client.reliableAcknowledge,
        client.dropReason ? client.dropReason : "none");
}

static int32_t RunCheck(uint32_t seed)
{
    s_random.seed(seed);
    srand(seed);
    try
    {
        Initialize();
        CheckNetchan(0, 300);
        CheckNetchan(3, 3000);
        CheckLocalGame();
        CheckRemoteGame(10000);
    }
    catch (const NetCheckError &error)
    {
        PrintConnection();
        Fail("Com_Error %i: %s", error.code, error.what());
    }
    catch (const std::runtime_error &error)
    {
        PrintConnection();
        Fail("%s", error.what());
    }

    const CheckCounts &counts = s_counts;
    printf("%i packets, %i lost, %i doubled\n", counts.packets, counts.lost, counts.doubled);
    printf("%i server frames, %i snapshots (%i deltas, %i of the kill cam, %i of an older map not compared)\n",
        counts.serverFrames, counts.snapshots, counts.deltaSnapshots, counts.killcamSnapshots, counts.oldSnapshots);
    printf("%i entities, %i clients, %i archived player states\n", counts.entities, counts.clients,
        counts.archivedStates);
    printf("%i user commands, %i server commands, %i times all configstrings\n", counts.userCommands,
        counts.serverCommands, counts.configstringChecks);
    printf("%i steps back of the client's clock, %i old predictions because of one\n", counts.clockStepsBack,
        counts.oldPredictions);
    printf("%i warnings, %i of them from the coders\n", counts.warnings + s_coderWarnings, s_coderWarnings);
    if (counts.snapshots < counts.serverFrames / 3 || !counts.deltaSnapshots || !counts.killcamSnapshots
        || !counts.archivedStates || !counts.configstringChecks || counts.userCommands < counts.serverFrames)
        Fail("too little was compared");
    printf("%s: %i errors\n", s_counts.errors ? "FAILED" : "ok", s_counts.errors);
    return s_counts.errors ? 1 : 0;
}

} // namespace qos

// suqos_connectcheck [-v] [-48] [-listen <port> <seconds>] [seed]
int main(int argc, char **argv)
{
    uint32_t seed = 1;
    int32_t port = 0, seconds = 0;
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "-v"))
            qos::s_verbose = true;
        else if (!strcmp(argv[i], "-48")) // the protocol of the Client mod
            qos::msg_protocolVersion = qos::PROTOCOL_CONSOLATION;
        else if (!strcmp(argv[i], "-listen") && i + 2 < argc)
        {
            port = atoi(argv[++i]);
            seconds = atoi(argv[++i]);
        }
        else
            seed = static_cast<uint32_t>(strtoul(argv[i], nullptr, 10));
    }
    if (port)
    {
        qos::Initialize();
        qos::Listen(port, seconds);
        return 0;
    }
    return qos::RunCheck(seed);
}
