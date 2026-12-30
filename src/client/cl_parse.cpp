// The messages of the server (cl_parse_mp.cpp).

#include "cl_local.h"

#include "server/sv_public.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

constexpr int32_t NO_ENTITY = 99999;
// A frame can be a base for a delta while its entities are in the ring. That is sure for up to 128 in a frame.
constexpr int32_t MAX_DELTA_AGE = MAX_PARSE_ENTITIES - 128;

// Names: 0x1055BC20
static constexpr const char *svcNames[] = {"svc_nop", "svc_gamestate", "svc_configstring", "svc_baseline",
    "svc_dynentstate", "svc_destructiblestate", "svc_serverCommand", "svc_snapshot", "svc_EOF"};

static void ShowNet(const msg_t *msg, const char *text)
{
    if (cl_shownet.Int() >= 2)
        Net_Printf(NET_CHANNEL_CLIENT, "%3i:%s\n", msg->readcount - 1, text);
}

static void ShowElement(const msg_t *msg, const char *what, int32_t number)
{
    if (cl_shownet.Int() == 3)
        Net_Printf(NET_CHANNEL_CLIENT, "%3i:  %s: %i\n", msg->readcount, what, number);
}

static bool IsAtEnd(const msg_t *msg)
{
    return msg->readcount > msg->cursize + msg->splitSize;
}

// ---------------------------------------------------------------------------------------------------------------------
// Snapshots

// The entities of an older frame in their order.
template <typename State, int32_t RingSize> class OldStates
{
public:
    OldStates(const State (&ring)[RingSize], int32_t first, int32_t count)
        : m_ring(ring), m_first(first), m_count(count)
    {
    }
    const State *Get() const
    {
        return m_index < m_count ? &m_ring[(m_first + m_index) & (RingSize - 1)] : nullptr;
    }
    void Next() { ++m_index; }

private:
    const State (&m_ring)[RingSize];
    int32_t m_first;
    int32_t m_count;
    int32_t m_index = 0;
};

// jb_mp_s: 0x1030CEB0
static void CL_ParsePacketEntities(msg_t *msg, const clSnapshot_t *oldFrame, clSnapshot_t *frame)
{
    frame->parseEntitiesNum = cl->parseEntitiesNum;
    frame->numEntities = 0;
    OldStates old(cl->parseEntities, oldFrame ? oldFrame->parseEntitiesNum : 0, oldFrame ? oldFrame->numEntities : 0);
    const auto oldNumber = [&] { return old.Get() ? old.Get()->number : NO_ENTITY; };
    const auto next = [&]() -> entityState_t * {
        return &cl->parseEntities[cl->parseEntitiesNum & (MAX_PARSE_ENTITIES - 1)];
    };
    const auto keep = [&] {
        ++cl->parseEntitiesNum;
        ++frame->numEntities;
    };
    const auto copyUnchanged = [&] {
        ShowElement(msg, "unchanged", oldNumber());
        *next() = *old.Get();
        keep();
        old.Next();
    };

    while (!msg->overflowed)
    {
        const int32_t number = MSG_ReadEntityIndex(msg, GENTITYNUM_BITS);
        if (number == ENTITYNUM_NONE)
            break;
        if (IsAtEnd(msg))
            Net_Error(NET_ERR_DROP, "\025CL_ParsePacketEntities: end of message");
        if (static_cast<uint32_t>(number) >= MAX_GENTITIES)
        {
            msg->overflowed = 1;
            break;
        }
        while (oldNumber() < number && !msg->overflowed)
            copyUnchanged();

        const bool hasOld = oldNumber() == number;
        ShowElement(msg, hasOld ? "delta" : "baseline", number);
        const entityState_t *from = hasOld ? old.Get() : &cl->entityBaselines[number];
        if (!MSG_ReadDeltaEntity(msg, frame->serverTime, from, next(), number))
            keep();
        if (hasOld)
            old.Next();
    }
    while (old.Get() && !msg->overflowed)
        copyUnchanged();
    if (cl_shownuments.Enabled())
        Net_Printf(NET_CHANNEL_CLIENT, "Entities in packet: %i\n", frame->numEntities);
}

// jb_mp_s: 0x1030CAD0. The DLL also compares the voice bits with its session here: cl_voice.cpp reads them from the
// snapshot.
static void CL_ParsePacketClients(msg_t *msg, const clSnapshot_t *oldFrame, clSnapshot_t *frame)
{
    frame->parseClientsNum = cl->parseClientsNum;
    frame->numClients = 0;
    OldStates old(cl->parseClients, oldFrame ? oldFrame->parseClientsNum : 0, oldFrame ? oldFrame->numClients : 0);
    const auto oldNumber = [&] { return old.Get() ? old.Get()->clientIndex : NO_ENTITY; };
    const auto next = [&]() -> clientState_t * {
        return &cl->parseClients[cl->parseClientsNum & (MAX_PARSE_CLIENTS - 1)];
    };
    const auto keep = [&] {
        ++cl->parseClientsNum;
        ++frame->numClients;
    };
    const auto copyUnchanged = [&] {
        ShowElement(msg, "unchanged", oldNumber());
        *next() = *old.Get();
        keep();
        old.Next();
    };

    while (!msg->overflowed && MSG_ReadBit(msg) == 1)
    {
        const int32_t number = MSG_ReadEntityIndex(msg, MSG_ClientNumBits());
        if (IsAtEnd(msg))
            Net_Error(NET_ERR_DROP, "\025CL_ParsePacketClients: end of message");
        while (oldNumber() < number)
            copyUnchanged();

        const bool hasOld = oldNumber() == number;
        ShowElement(msg, hasOld ? "delta" : "baseline", number);
        if (!MSG_ReadDeltaClient(msg, frame->serverTime, hasOld ? old.Get() : nullptr, next(), number))
            keep();
        if (hasOld)
            old.Next();
    }
    while (old.Get() && !msg->overflowed)
        copyUnchanged();
    if (cl_shownuments.Enabled())
        Net_Printf(NET_CHANNEL_CLIENT, "Clients in packet: %i\n", frame->numClients);
}

// The frame the new one is a delta of. nullptr and discarded: there is none, and without it the message is
// useless.
static const clSnapshot_t *GetDeltaFrame(msg_t *msg, int32_t deltaNum, bool *discarded)
{
    *discarded = false;
    if (deltaNum <= 0)
        return nullptr;
    const clSnapshot_t *old = &cl->snapshots[deltaNum & (PACKET_BACKUP - 1)];
    if (!old->valid)
        Net_PrintWarning(NET_CHANNEL_CLIENT, "Delta from invalid frame (not supposed to happen!).\n");
    else if (old->messageNum != deltaNum)
        Net_DPrintf(NET_CHANNEL_CLIENT, "Delta frame too old.\n");
    else if (cl->parseEntitiesNum - old->parseEntitiesNum > MAX_DELTA_AGE)
        Net_DPrintf(NET_CHANNEL_CLIENT, "Delta parseEntitiesNum too old.\n");
    else if (cl->parseClientsNum - old->parseClientsNum > MAX_DELTA_AGE)
        Net_DPrintf(NET_CHANNEL_CLIENT, "Delta parseClientsNum too old.\n");
    else
        return old;
    MSG_Discard(msg);
    *discarded = true;
    return nullptr;
}

// jb_mp_s: 0x1030D2A0
static void CL_ParseSnapshot(msg_t *msg)
{
    // Only a snapshot that was read to its end replaces the current one.
    static clSnapshot_t newSnap;
    memset(&newSnap, 0, sizeof(newSnap));
    newSnap.serverCommandNum = clc->serverCommandSequence;
    newSnap.serverTime = MSG_ReadLong(msg);
    newSnap.messageNum = clc->serverMessageSequence;
    const int32_t lastFrame = MSG_ReadByte(msg);
    newSnap.deltaNum = lastFrame ? newSnap.messageNum - lastFrame : -1;
    newSnap.snapFlags = MSG_ReadByte(msg);

    bool discarded;
    const clSnapshot_t *old = GetDeltaFrame(msg, newSnap.deltaNum, &discarded);
    if (discarded)
        return;
    newSnap.valid = 1;

    ShowNet(msg, "playerstate");
    MSG_ReadDeltaPlayerstate(
        msg, newSnap.serverTime, old ? &old->ps : nullptr, &newSnap.ps, true, CL_GetPredictedState, nullptr);
    MSG_ClearLastReferencedEntity(msg);
    ShowNet(msg, "packet entities");
    CL_ParsePacketEntities(msg, old, &newSnap);
    MSG_ClearLastReferencedEntity(msg);
    ShowNet(msg, "packet clients");
    CL_ParsePacketClients(msg, old, &newSnap);
    if (msg->overflowed)
        return;

    // The frames of the messages that did not come are no base for anything.
    int32_t lost = cl->snap.messageNum + 1;
    if (newSnap.messageNum - lost >= PACKET_BACKUP)
        lost = newSnap.messageNum - (PACKET_BACKUP - 1);
    for (; lost < newSnap.messageNum; ++lost)
        cl->snapshots[lost & (PACKET_BACKUP - 1)].valid = 0;

    cl->oldSnapServerTime = cl->snap.serverTime;
    cl->snap = newSnap;
    // The first message with the last command the server has run says how long that took.
    cl->snap.ping = 999;
    for (int32_t i = 0; i < PACKET_BACKUP; ++i)
    {
        const outPacket_t &packet =
            cl->outPackets[(clc->netchan.outgoingSequence - 1 - i) & (PACKET_BACKUP - 1)];
        if (cl->snap.ps.commandTime >= packet.serverTime)
        {
            cl->snap.ping = cls.realtime - packet.realtime;
            break;
        }
    }
    cl->snapshots[cl->snap.messageNum & (PACKET_BACKUP - 1)] = cl->snap;
    if (cl_shownet.Int() == 3)
    {
        Net_Printf(NET_CHANNEL_CLIENT, "   snapshot:%i  delta:%i  ping:%i\n", cl->snap.messageNum, cl->snap.deltaNum,
            cl->snap.ping);
    }
    cl->newSnapshots = true;
}

// ---------------------------------------------------------------------------------------------------------------------
// The gamestate

// jb_mp_s: 0x1030C8D0
void CL_SystemInfoChanged()
{
    const char *info = CL_GetConfigString(SV_CS_SYSTEMINFO);
    cl->serverId = atoi(Info_ValueForKey(info, "sv_serverid"));
    // Without cheats the DLL also puts every CHEAT dvar back to its default here (0x102779F0). The engine does that
    // when sv_cheats becomes 0 below.
    if (SV_IsRunning())
        return;
    if (*info == '\\')
        ++info;
    while (*info)
    {
        char key[MAX_STRING_CHARS];
        const size_t keyLength = strcspn(info, "\\");
        Net_Sprintf(key, "%.*s", static_cast<int32_t>(keyLength), info);
        info += keyLength;
        if (!*info)
            return;
        ++info;
        char value[MAX_STRING_CHARS];
        const size_t valueLength = strcspn(info, "\\");
        Net_Sprintf(value, "%.*s", static_cast<int32_t>(valueLength), info);
        info += valueLength;
        if (*info)
            ++info;
        if (!key[0])
            return;
        net_host.setDvar(key, value);
    }
}

// jb_mp_s: 0x1030D690
static void CL_ParseGamestate(msg_t *msg)
{
    cl_engine.fadeOutSounds();
    clc->connectPacketCount = 0;
    CL_ClearState();
    MSG_ClearLastReferencedEntity(msg);
    float mapCenter[3] = {};
    MSG_SetClientMapCenter(mapCenter);
    clc->serverCommandSequence = MSG_ReadLong(msg);

    gameState_t &gameState = cl->gameState;
    gameState.dataCount = 1; // offset 0 is the empty string
    for (;;)
    {
        const int32_t command = MSG_ReadByte(msg);
        if (command == svc_EOF)
            break;
        if (command == svc_configstring)
        {
            while (MSG_ReadBit(msg) == 1)
            {
                const int32_t index = MSG_ReadBits(msg, CONFIGSTRING_NET_BITS);
                if (static_cast<uint32_t>(index) >= MAX_CONFIGSTRINGS)
                    Net_Error(NET_ERR_DROP, "\025configstring > MAX_CONFIGSTRINGS");
                char text[BIG_INFO_STRING];
                MSG_ReadBigString(msg, text);
                const int32_t size = static_cast<int32_t>(strlen(text)) + 1;
                if (gameState.dataCount + size > MAX_GAMESTATE_CHARS)
                    Net_Error(NET_ERR_DROP, "\025MAX_GAMESTATE_CHARS exceeded");
                gameState.stringOffsets[index] = gameState.dataCount;
                memcpy(&gameState.stringData[gameState.dataCount], text, size);
                gameState.dataCount += size;
            }
            // SUQOS: DEVIATION - how player numbers are sent from here on. A server of this program has chosen it.
            if (!SV_IsRunning())
                Com_SetPlayerSlots(atoi(Info_ValueForKey(CL_GetConfigString(SV_CS_SERVERINFO), "sv_maxclients")));
            // The baselines need it.
            memset(mapCenter, 0, sizeof(mapCenter));
            sscanf_s(CL_GetConfigString(CS_MAPCENTER), "%f %f %f", &mapCenter[0], &mapCenter[1], &mapCenter[2]);
            MSG_SetClientMapCenter(mapCenter);
        }
        else if (command == svc_baseline)
        {
            MSG_ClearLastReferencedEntity(msg);
            const int32_t number = MSG_ReadEntityIndex(msg, GENTITYNUM_BITS);
            if (static_cast<uint32_t>(number) >= MAX_GENTITIES)
                Net_Error(NET_ERR_DROP, "\025Baseline number out of range: %i", number);
            static constexpr entityState_t none{};
            MSG_ReadDeltaEntity(msg, 0, &none, &cl->entityBaselines[number], number);
        }
        else
        {
            Net_PrintWarning(NET_CHANNEL_CLIENT, "CL_ParseGamestate: bad command byte %d\n", command);
            MSG_Discard(msg);
            return;
        }
        if (msg->overflowed)
            return;
    }
    clc->clientNum = MSG_ReadLong(msg);
    clc->checksumFeed = MSG_ReadLong(msg);
    if (msg->overflowed)
        return;

    CL_SystemInfoChanged();
    CL_DownloadsComplete();
    MSG_ReadByte(msg); // svc_destructiblestate
    cl_game.readDestructibles(msg);
    net_host.setDvar("cl_paused", "0");
}

// ---------------------------------------------------------------------------------------------------------------------

// jb_mp_s: 0x1030C520
static void CL_ParseCommandString(msg_t *msg)
{
    const int32_t sequence = MSG_ReadLong(msg);
    char text[MAX_STRING_CHARS];
    MSG_ReadString(msg, text);
    if (clc->serverCommandSequence >= sequence)
        return; // again, because our answer did not come through
    clc->serverCommandSequence = sequence;
    Net_StrCpy(clc->serverCommands[sequence & (MAX_RELIABLE_COMMANDS - 1)], text);
}

// jb_mp_s: 0x1030D960
void CL_ParseServerMessage(msg_t *msg)
{
    if (cl_shownet.Int() == 1)
        Net_Printf(NET_CHANNEL_CLIENT, "%i ", msg->cursize);
    else if (cl_shownet.Int() >= 2)
        Net_Printf(NET_CHANNEL_CLIENT, "------------------\n");

    static uint8_t data[MAX_MSGLEN]; // 0x12B98F98
    msg_t body;
    MSG_Init(&body, data, sizeof(data));
    const int32_t compressedSize = msg->cursize - msg->readcount;
    const int32_t size = MSG_ReadBitsCompress(msg->data + msg->readcount, compressedSize, data, sizeof(data));
    if (static_cast<uint32_t>(compressedSize) > MAX_MSGLEN || size < 0)
        Net_Error(NET_ERR_DROP, "Compressed msg overflow in CL_ParseServerMessage");
    body.cursize = size;

    for (;;)
    {
        if (body.overflowed || body.readcount >= body.cursize)
        {
            body.overflowed = 1;
            break;
        }
        const int32_t command = MSG_ReadByte(&body);
        if (command == svc_EOF)
            break;
        if (command < svc_EOF)
            ShowNet(&body, svcNames[command]);
        else if (cl_shownet.Int() >= 2)
            Net_Printf(NET_CHANNEL_CLIENT, "%3i:BAD CMD %i\n", body.readcount - 1, command);
        if (command == svc_nop)
            continue;
        if (command == svc_gamestate)
            CL_ParseGamestate(&body);
        else if (command == svc_serverCommand)
            CL_ParseCommandString(&body);
        else if (command == svc_snapshot)
            CL_ParseSnapshot(&body);
        else
        {
            Net_PrintWarning(NET_CHANNEL_CLIENT, "CL_ParseServerMessage: Illegible server message %d\n", command);
            MSG_Discard(msg);
            return;
        }
    }
    if (body.overflowed)
        MSG_Discard(msg);
    else
        ShowNet(&body, "END OF MESSAGE");
}

} // namespace qos
