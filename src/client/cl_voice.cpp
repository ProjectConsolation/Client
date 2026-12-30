// Voice between the players (cl_voice.cpp). It does not go through the server's messages: the player's machine sends
// it to the others with out of band packets, "v", the talker, a bit for each client it is to be passed on to, the
// number of frames, and the frames of 10 bytes.
//
// SUQOS: DEVIATION - the DLL finds out with "vt" packets who can reach whom, and builds a list of routes from that
// (CL_BuildRouteList, 0x10300C40). Here only the way to the host is sure, so the host passes everything on. The DLL
// does the same for a client whose voiceConnectivityBits are 1. The packets are the DLL's. So the test commands
// voicefail (0x1031DB10) and forcevoicefail (0x1031DA60), which break a route, have nothing to change here.

#include "cl_local.h"

#include "server/sv_public.h"

#include <cstring>

namespace qos
{

constexpr int32_t MAX_VOICE_FRAMES = 10; // in one packet of ours
constexpr int32_t MAX_RECEIVED_FRAMES = 40;
constexpr int32_t VOICE_SEND_MSEC = 200;
constexpr int32_t HOST_CLIENT = 0;

static NetDvar xenon_voiceDebug = NetDvarBool("xenon_voiceDebug", false, 0, "Debug voice communication");
static NetDvar xenon_maxVoicePacketsPerSec = NetDvarInt("xenon_maxVoicePacketsPerSec", "100", 0, NET_DVAR_INT_MAX, 0,
    "Max voice packets per second a client will send");
static NetDvar xenon_maxVoicePacketsPerSecForServer = NetDvarInt("xenon_maxVoicePacketsPerSecForServer", "20", 0,
    NET_DVAR_INT_MAX, 0, "Max voice packets per second the server will send");

static uint8_t s_frames[MAX_VOICE_FRAMES][VOICE_FRAME_BYTES]; // 0x11C754F0
static int32_t s_frameCount;                                  // 0x11C75554
static int32_t s_lastSendTime;
static int32_t s_packetsThisFrame; // 0x11255B44

void CL_InitVoice()
{
    xenon_voiceDebug.Register();
    xenon_maxVoicePacketsPerSec.Register();
    xenon_maxVoicePacketsPerSecForServer.Register();
}

void CL_ClearVoice()
{
    s_frameCount = 0;
    s_packetsThisFrame = 0;
}

// Only the first 12 players have their addresses in the config strings.
static bool IsClientNum(int32_t clientNum)
{
    return clientNum >= 0 && clientNum < STOCK_MAX_CLIENTS;
}

// Where another player's machine is. false: not connected, a test client, or on this machine.
static bool GetClientAddress(int32_t clientNum, netadr_t *adr)
{
    if (clientNum == HOST_CLIENT && !SV_IsRunning())
    {
        *adr = clc->netchan.remoteAddress;
        return adr->type == NA_IP;
    }
    NetXnAddr address;
    if (clientNum == clc->clientNum || !NET_StringToXnAddr(CL_GetConfigString(SV_CS_CLIENT_XNADDR + clientNum), &address))
        return false;
    *adr = NET_XnAddrToAdr(address);
    return adr->type == NA_IP;
}

// jb_mp_s: 0x103010B0
static void SendVoicePacket(int32_t clientNum, const msg_t &msg)
{
    const int32_t limit =
        SV_IsRunning() ? xenon_maxVoicePacketsPerSecForServer.Int() : xenon_maxVoicePacketsPerSec.Int();
    if (s_packetsThisFrame > limit)
    {
        if (xenon_voiceDebug.Enabled())
        {
            Net_Printf(NET_CHANNEL_CLIENT,
                "Dropping voice packet to client %i because we're trying to send too many this frame\n", clientNum);
        }
        return;
    }
    ++s_packetsThisFrame;
    netadr_t adr;
    if (GetClientAddress(clientNum, &adr))
        NET_OutOfBandVoiceData(NS_CLIENT1, adr, {msg.data, static_cast<size_t>(msg.cursize)});
}

static void StartVoicePacket(
    msg_t *msg, uint8_t (&data)[MAX_CLIENT_MSGLEN], int32_t talker, uint32_t relayBits, int32_t frameCount)
{
    MSG_Init(msg, data, sizeof(data));
    MSG_WriteString(msg, "v");
    MSG_WriteByte(msg, talker);
    MSG_WriteLong(msg, static_cast<int32_t>(relayBits));
    MSG_WriteByte(msg, frameCount);
}

// jb_mp_s: 0x10301B90
static void SendFrames()
{
    uint32_t listeners = 0;
    for (int32_t i = 0; i < STOCK_MAX_CLIENTS; ++i)
    {
        if (i != clc->clientNum && *CL_GetConfigString(SV_CS_CLIENT_XUID + i) && cl_engine.shouldSendVoice(i))
            listeners |= 1u << i;
    }
    const auto send = [](int32_t clientNum, uint32_t relayBits) {
        uint8_t data[MAX_CLIENT_MSGLEN];
        msg_t msg;
        StartVoicePacket(&msg, data, clc->clientNum, relayBits, s_frameCount);
        MSG_WriteData(&msg, s_frames, s_frameCount * VOICE_FRAME_BYTES);
        SendVoicePacket(clientNum, msg);
    };
    if (!SV_IsRunning())
    {
        if (listeners)
            send(HOST_CLIENT, listeners);
        return;
    }
    for (int32_t i = 0; i < STOCK_MAX_CLIENTS; ++i)
    {
        if (listeners & 1u << i)
            send(i, 1u << i);
    }
}

void CL_AddVoiceFrame(const uint8_t (&frame)[VOICE_FRAME_BYTES])
{
    // CL_WriteVoicePackets empties it every frame
    if (clc->state == CA_ACTIVE && s_frameCount < MAX_VOICE_FRAMES)
        memcpy(s_frames[s_frameCount++], frame, VOICE_FRAME_BYTES);
}

// jb_mp_s: 0x1031DB90, 0x1031DC20
void CL_WriteVoicePackets()
{
    s_packetsThisFrame = 0;
    const int32_t now = net_host.milliseconds();
    if (now - s_lastSendTime < VOICE_SEND_MSEC && s_frameCount < MAX_VOICE_FRAMES)
        return;
    if (s_frameCount > 0 && clc->state == CA_ACTIVE)
        SendFrames();
    s_frameCount = 0;
    s_lastSendTime = now;
}

// Does the packet come from that player, or from the host that passes it on?
static bool IsFromClientOrHost(const netadr_t &from, int32_t talker)
{
    if (!SV_IsRunning())
        return NET_CompareAdr(from, clc->netchan.remoteAddress);
    netadr_t adr;
    return GetClientAddress(talker, &adr) && NET_CompareAdr(from, adr);
}

// jb_mp_s: 0x10301730
void CL_VoicePacket(const netadr_t &from, msg_t *msg)
{
    const int32_t talker = MSG_ReadByte(msg);
    if (!IsClientNum(talker))
    {
        Net_Printf(NET_CHANNEL_CLIENT, "Invalid voice packet - talker was %i\n", talker);
        return;
    }
    const uint32_t relayBits = static_cast<uint32_t>(MSG_ReadLong(msg));
    const int32_t frameCount = MSG_ReadByte(msg);
    if (clc->state < CA_PRIMED)
        return;
    if (talker == clc->clientNum)
    {
        Net_Printf(NET_CHANNEL_CLIENT,
            "Received voice packet from ourself?  (our client num is %i)  relayList is %i\n", clc->clientNum,
            static_cast<int32_t>(relayBits));
        return;
    }
    if (frameCount < 1 || frameCount > MAX_RECEIVED_FRAMES)
    {
        Net_Printf(NET_CHANNEL_CLIENT, "Received invalid numPackets in a voice packet: numPackets is %i\n",
            frameCount);
        return;
    }
    // SUQOS: DEVIATION - on XNet only the players can send. Without this check a stranger's packet would go to all.
    if (!IsFromClientOrHost(from, talker))
        return;

    uint8_t frames[MAX_RECEIVED_FRAMES][VOICE_FRAME_BYTES];
    MSG_ReadData(msg, frames, frameCount * VOICE_FRAME_BYTES);
    if (msg->overflowed)
        return;
    const uint32_t ourBit = 1u << clc->clientNum;
    if ((!relayBits || relayBits & ourBit) && !cl_engine.isMuted(talker))
    {
        for (int32_t i = 0; i < frameCount; ++i)
            cl_engine.incomingVoice(talker, frames[i]);
    }

    const uint32_t others = relayBits & ~ourBit & ((1u << STOCK_MAX_CLIENTS) - 1);
    if (!others || !SV_IsRunning())
        return;
    uint8_t data[MAX_CLIENT_MSGLEN];
    msg_t relayed;
    StartVoicePacket(&relayed, data, talker, 0, frameCount);
    MSG_WriteData(&relayed, frames, frameCount * VOICE_FRAME_BYTES);
    for (int32_t i = 0; i < STOCK_MAX_CLIENTS; ++i)
    {
        if (!(others & 1u << i))
            continue;
        if (xenon_voiceDebug.Enabled())
            Net_Printf(NET_CHANNEL_CLIENT, "relaying voice: %i to client %i from client %i\n", frameCount, i, talker);
        SendVoicePacket(i, relayed);
    }
}

// Another player tests whether it can reach us. The DLL tells the host of the party with "ihear". No route depends on
// that here. jb_mp_s: 0x10301AF0
void CL_VoiceTestPacket(msg_t *msg)
{
    const int32_t talker = MSG_ReadByte(msg);
    if (IsClientNum(talker))
        Net_DPrintf(NET_CHANNEL_CLIENT, "We can hear client %i\n", talker);
    else
        Net_Printf(NET_CHANNEL_CLIENT, "Invalid voice packet - talker was %i\n", talker);
}

// "relay <client>" and a text that is an out of band packet for that client. jb_mp_s: 0x1031DCE0
void CL_RelayPacket(const netadr_t &from, const NetArgs &args, msg_t *msg)
{
    const int32_t target = args.Int(1);
    if (!SV_IsRunning() || clc->state < CA_PRIMED || !IsClientNum(target))
        return;
    if (target == clc->clientNum)
    {
        Net_PrintWarning(NET_CHANNEL_CLIENT, "We were asked to relay a packet to ourself (client %i)\n", target);
        return;
    }
    bool isPlayer = false;
    for (int32_t i = 0; i < STOCK_MAX_CLIENTS && !isPlayer; ++i)
        isPlayer = IsFromClientOrHost(from, i);
    netadr_t adr;
    if (!isPlayer || !GetClientAddress(target, &adr))
        return;
    char text[MAX_STRING_CHARS];
    MSG_ReadString(msg, text);
    NET_OutOfBandVoiceData(NS_CLIENT1, adr, {reinterpret_cast<const uint8_t *>(text), strlen(text) + 1});
}

} // namespace qos
