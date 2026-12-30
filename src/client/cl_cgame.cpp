// What the client game gets from the client, and the time it draws (cl_cgame_mp.cpp).

#include "cl_local.h"

#include "server/sv_public.h"

#include <cstdlib>
#include <cstring>
#include <optional>

namespace qos
{

// ---------------------------------------------------------------------------------------------------------------------
// Snapshots and configstrings

// jb_mp_s: 0x103024A0
void CL_GetCurrentSnapshotNumber(int32_t *snapshotNumber, int32_t *serverTime)
{
    *snapshotNumber = cl->snap.messageNum;
    *serverTime = cl->snap.serverTime;
}

// jb_mp_s: 0x10302B50
bool CL_GetSnapshot(int32_t snapshotNumber, snapshot_t *snapshot)
{
    if (snapshotNumber > cl->snap.messageNum)
        Net_Error(NET_ERR_DROP, "\025CL_GetSnapshot: snapshotNumber > cl->snapshot.messageNum");
    if (cl->snap.messageNum - snapshotNumber >= PACKET_BACKUP)
        return false;
    const clSnapshot_t &from = cl->snapshots[snapshotNumber & (PACKET_BACKUP - 1)];
    if (!from.valid || cl->parseEntitiesNum - from.parseEntitiesNum >= MAX_PARSE_ENTITIES
        || cl->parseClientsNum - from.parseClientsNum >= MAX_PARSE_CLIENTS)
        return false;

    snapshot->snapFlags = from.snapFlags;
    snapshot->serverCommandSequence = from.serverCommandNum;
    snapshot->ping = from.ping;
    snapshot->serverTime = from.serverTime;
    snapshot->ps = from.ps;
    int32_t count = from.numEntities;
    if (count > MAX_SNAPSHOT_ENTITIES)
    {
        Net_DPrintf(NET_CHANNEL_CLIENT, "CL_GetSnapshot: truncated %i entities to %i\n", count,
            MAX_SNAPSHOT_ENTITIES);
        count = MAX_SNAPSHOT_ENTITIES;
    }
    snapshot->numEntities = count;
    for (int32_t i = 0; i < count; ++i)
        snapshot->entities[i] = cl->parseEntities[(from.parseEntitiesNum + i) & (MAX_PARSE_ENTITIES - 1)];
    count = from.numClients < com_playerSlots ? from.numClients : com_playerSlots;
    snapshot->numClients = count;
    for (int32_t i = 0; i < count; ++i)
        snapshot->clients[i] = cl->parseClients[(from.parseClientsNum + i) & (MAX_PARSE_CLIENTS - 1)];
    return true;
}

const char *CL_GetConfigString(int32_t index)
{
    if (static_cast<uint32_t>(index) >= MAX_CONFIGSTRINGS)
        Net_Error(NET_ERR_DROP, "\025configstring > MAX_CONFIGSTRINGS");
    return &cl->gameState.stringData[cl->gameState.stringOffsets[index]];
}

int32_t CL_GetPing()
{
    return cl->snap.ping;
}

// The text lies without gaps, so all of it moves. jb_mp_s: 0x10302EA0
static void ConfigStringModified(const NetArgs &args)
{
    const int32_t index = args.Int(1);
    if (static_cast<uint32_t>(index) >= MAX_CONFIGSTRINGS)
        Net_Error(NET_ERR_DROP, "\025configstring > MAX_CONFIGSTRINGS");
    const char *value = args[2];
    if (!strcmp(CL_GetConfigString(index), value))
        return;

    static gameState_t old;
    old = cl->gameState;
    gameState_t &gameState = cl->gameState;
    memset(&gameState, 0, sizeof(gameState));
    gameState.dataCount = 1;
    for (int32_t i = 0; i < MAX_CONFIGSTRINGS; ++i)
    {
        const char *text = i == index ? value : &old.stringData[old.stringOffsets[i]];
        if (!*text)
            continue;
        const int32_t size = static_cast<int32_t>(strlen(text)) + 1;
        if (gameState.dataCount + size > MAX_GAMESTATE_CHARS)
            Net_Error(NET_ERR_DROP, "\025MAX_GAMESTATE_CHARS exceeded");
        gameState.stringOffsets[i] = gameState.dataCount;
        memcpy(&gameState.stringData[gameState.dataCount], text, size);
        gameState.dataCount += size;
    }
    if (index == SV_CS_SYSTEMINFO)
        CL_SystemInfoChanged();
}

// ---------------------------------------------------------------------------------------------------------------------
// Server commands

static std::optional<NetArgs> s_serverCommand;
static char s_bigConfigString[BIG_INFO_STRING]; // 0x1127FDC8

const NetArgs &CL_GetServerCommandArgs()
{
    return *s_serverCommand;
}

int32_t CL_GetServerCommandSequence()
{
    return clc->serverCommandSequence;
}

[[noreturn]] static void ServerDisconnected(const NetArgs &args)
{
    const char *reason = args[1];
    if (!Net_StrICmp(reason, "EXE_MATCHENDED")
        || (CL_DvarBool("xblive_rankedmatch") && !Net_StrICmp(reason, "EXE_SERVERQUIT")))
        Net_Error(NET_ERR_DISCONNECT, "EXE_DISCONNECTED");
    if (args.Count() < 2)
        Net_Error(NET_ERR_SERVERDISCONNECT, "EXE_SERVER_DISCONNECTED");
    char reasonText[MAX_STRING_CHARS];
    Net_StrCpy(reasonText, cl_engine.localize(reason));
    const char *format = cl_engine.localize("EXE_SERVERDISCONNECTREASON");
    if (const char *place = strstr(format, "&&1"))
    {
        Net_Error(NET_ERR_SERVERDISCONNECT, "%.*s%s%s", static_cast<int32_t>(place - format), format,
            static_cast<const char *>(reasonText), place + 3);
    }
    Net_Error(NET_ERR_SERVERDISCONNECT, "%s", format);
}

static void AddToBigConfigString(const NetArgs &args)
{
    const size_t length = strlen(s_bigConfigString);
    if (length + strlen(args[2]) >= sizeof(s_bigConfigString))
        Net_Error(NET_ERR_DROP, "\025bcs exceeded BIG_INFO_STRING");
    Net_StrCpy(s_bigConfigString + length, args[2], static_cast<int32_t>(sizeof(s_bigConfigString) - length));
}

// jb_mp_s: 0x10303180
bool CL_CGameNeedsServerCommand(int32_t serverCommandNumber)
{
    if (serverCommandNumber <= clc->serverCommandSequence - MAX_RELIABLE_COMMANDS)
    {
        Net_Printf(NET_CHANNEL_CLIENT, "===== CL_CGameNeedsServerCommand =====\n");
        Net_Printf(NET_CHANNEL_CLIENT, "serverCommandNumber: %d\n", serverCommandNumber & (MAX_RELIABLE_COMMANDS - 1));
        for (int32_t i = 0; i < MAX_RELIABLE_COMMANDS; ++i)
            Net_Printf(NET_CHANNEL_CLIENT, "cmd %5d: %s\n", i, clc->serverCommands[i]);
        Net_Error(NET_ERR_DROP, "\025CL_CGameNeedsServerCommand: \024EXE_ERR_RELIABLE_CYCLED_OUT");
    }
    if (serverCommandNumber > clc->serverCommandSequence)
        Net_Error(NET_ERR_DROP, "\025CL_CGameNeedsServerCommand: \024EXE_ERR_NOT_RECEIVED");

    const char *text = clc->serverCommands[serverCommandNumber & (MAX_RELIABLE_COMMANDS - 1)];
    clc->lastExecutedServerCommand = serverCommandNumber;
    if (cl_showServerCommands.Enabled())
        Net_DPrintf(NET_CHANNEL_CLIENT, "serverCommand: %i : %s\n", serverCommandNumber, text);

    s_serverCommand.emplace(text);
    switch (*(*s_serverCommand)[0])
    {
    case 'B':
    case 'n':
        cl_engine.clearMessages();
        memset(cl->cmds, 0, sizeof(cl->cmds));
        return true;
    case 'w':
        ServerDisconnected(*s_serverCommand);
    case 'd':
        // The rest of the line is the value, whatever is in it.
        s_serverCommand.emplace(text, 3);
        ConfigStringModified(*s_serverCommand);
        return true;
    case 'x':
        s_serverCommand.emplace(text, 3);
        Net_Sprintf(s_bigConfigString, "%c %s %s", 'd', (*s_serverCommand)[1], (*s_serverCommand)[2]);
        return false;
    case 'y':
        s_serverCommand.emplace(text, 3);
        AddToBigConfigString(*s_serverCommand);
        return false;
    case 'z':
        s_serverCommand.emplace(text, 3);
        AddToBigConfigString(*s_serverCommand);
        s_serverCommand.emplace(s_bigConfigString, 3);
        ConfigStringModified(*s_serverCommand);
        return true;
    default:
        return true;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The prediction

// Keeps what the client game predicted, once for each command time. jb_mp_s: 0x1030C450
void CL_SavePredictedState()
{
    if (cl->predictions[(cl->predictionIndex + PREDICTION_COUNT - 1) % PREDICTION_COUNT].serverTime
        == cl->cgamePredictedDataServerTime)
        return;
    ClientPredictedState_t &prediction = cl->predictions[cl->predictionIndex];
    prediction.serverTime = cl->cgamePredictedDataServerTime;
    memcpy(prediction.origin, cl->cgameOrigin, sizeof(prediction.origin));
    memcpy(prediction.velocity, cl->cgameVelocity, sizeof(prediction.velocity));
    prediction.bobCycle = cl->cgameBobCycle;
    prediction.movementDir = cl->cgameMovementDir;
    cl->predictionIndex = (cl->predictionIndex + 1) % PREDICTION_COUNT;
}

// jb_mp_s: 0x1030C590
const ClientPredictedState_t *CL_GetPredictedState(void *, int32_t serverTime)
{
    for (int32_t i = 1; i <= PREDICTION_COUNT; ++i)
    {
        const ClientPredictedState_t &prediction =
            cl->predictions[(cl->predictionIndex + PREDICTION_COUNT - i) % PREDICTION_COUNT];
        if (prediction.serverTime > serverTime)
            continue;
        if (prediction.serverTime != serverTime)
        {
            Net_Printf(NET_CHANNEL_CLIENT, "Couldn't find exact match for servertime %i, using servertime %i\n",
                serverTime, prediction.serverTime);
        }
        return &prediction;
    }
    return nullptr;
}

void CL_SetUserCmdOrigin(const float *origin, const float *velocity, int32_t bobCycle, int32_t movementDir,
    int32_t serverTime)
{
    memcpy(cl->cgameOrigin, origin, sizeof(cl->cgameOrigin));
    memcpy(cl->cgameVelocity, velocity, sizeof(cl->cgameVelocity));
    cl->cgameBobCycle = bobCycle;
    cl->cgameMovementDir = movementDir;
    cl->cgamePredictedDataServerTime = serverTime;
}

// ---------------------------------------------------------------------------------------------------------------------
// The time

int32_t CL_GetServerTime()
{
    return cl->serverTime;
}

// jb_mp_s: 0x10302E00
static void FirstSnapshot()
{
    if (cl->snap.snapFlags & SNAPFLAG_NOT_ACTIVE)
        return; // the server still waits for our first command
    clc->state = CA_ACTIVE;
    cl->serverTimeDelta = cl->snap.serverTime - cls.realtime;
    cl->oldServerTime = cl->snap.serverTime;
    cl->serverTime = cl->snap.serverTime;
    clc->timeDemoBaseTime = cl->snap.serverTime;
    cl_engine.timeJumped();
    const char *action = net_host.dvarString("activeAction");
    if (*action)
    {
        net_host.addCommandText(action);
        net_host.addCommandText("\n");
        net_host.setDvar("activeAction", "");
    }
}

// Moves the client's clock towards the server's: one snapshot behind the newest one, and 5 ms more.
// jb_mp_s: 0x103027E0
static void AdjustTimeDelta()
{
    constexpr int32_t RESET_TIME = 500;
    constexpr int32_t FAST_TIME = 100;
    const bool show = cl_showTimeDelta.Enabled();
    const int32_t oldDelta = cl->serverTimeDelta;
    const int32_t newestDelta = cl->snap.serverTime - cls.realtime;
    const int32_t snapInterval = cl->snap.serverTime - cl->oldSnapServerTime;
    const int32_t ideal = newestDelta - snapInterval - 5;
    cl->newSnapshots = false;

    int32_t error = ideal - oldDelta;
    if (error <= 0)
        error = -error;
    else if (static_cast<uint32_t>(snapInterval) <= RESET_TIME) // not when the server's time went back
        error -= snapInterval;

    if (error > RESET_TIME)
    {
        cl->serverTimeDelta = newestDelta - 5;
        cl->oldServerTime = cl->snap.serverTime;
        cl->serverTime = cl->snap.serverTime;
        if (show)
            Net_Printf(NET_CHANNEL_CLIENT, "<RESET> ");
    }
    else if (error > FAST_TIME)
    {
        if (show)
            Net_Printf(NET_CHANNEL_CLIENT, "<FAST> ");
        cl->serverTimeDelta = (ideal + oldDelta) >> 1;
    }
    else if (cl_engine.timescale() == 1.0f)
    {
        if (cl->extrapolatedSnapshot)
        {
            cl->extrapolatedSnapshot = false;
            cl->serverTimeDelta -= 2;
        }
        else if (ideal > oldDelta)
            ++cl->serverTimeDelta;
        else if (ideal < oldDelta)
            --cl->serverTimeDelta;
    }
    if (cl->serverTimeDelta != oldDelta)
        cl_engine.timeNudged(cl->serverTimeDelta - oldDelta);
    if (show)
    {
        Net_Printf(NET_CHANNEL_CLIENT, "client time: %i, server time: %i\n", cls.realtime + cl->serverTimeDelta,
            cl->snap.serverTime);
        Net_Printf(NET_CHANNEL_CLIENT, "ideal delta: %i, current delta: %i\n", ideal, cl->serverTimeDelta);
    }
}

// jb_mp_s: 0x10303810
void CL_SetCGameTime()
{
    if (clc->state != CA_ACTIVE)
    {
        if (clc->state != CA_PRIMED || !cl->newSnapshots)
            return;
        cl->newSnapshots = false;
        FirstSnapshot();
        if (clc->state != CA_ACTIVE)
            return;
    }
    if (!cl->snap.valid)
        Net_Error(NET_ERR_DROP, "\025CL_SetCGameTime: !cl->snap.valid");
    if (CL_DvarInt("sv_paused") && CL_DvarInt("cl_paused") && SV_IsRunning())
        return;

    if (cl->snap.serverTime < cl->oldFrameServerTime)
    {
        if (!CL_IsLocalServer())
            Net_Error(NET_ERR_DROP, "\025cl->snap.serverTime < cl->oldFrameServerTime");
        FirstSnapshot();
    }
    cl->oldFrameServerTime = cl->snap.serverTime;

    const int32_t time = cl->serverTimeDelta + cls.realtime;
    cl->serverTime = time;
    if (cl->serverTime < cl->oldServerTime) // never back
        cl->serverTime = cl->oldServerTime;
    cl->oldServerTime = cl->serverTime;
    if (time >= cl->snap.serverTime - 5)
    {
        cl->extrapolatedSnapshot = true;
        if (cl_showTimeDelta.Enabled())
            Net_Printf(NET_CHANNEL_CLIENT, "Extrapolating snapshot!\n");
    }
    if (cl->newSnapshots)
        AdjustTimeDelta();
}

} // namespace qos
