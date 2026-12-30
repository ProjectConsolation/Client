// What the clients see: which entities, the messages, their rate, and the archive of old frames for the kill cam
// (sv_snapshot_mp.cpp, sv_archive_mp.cpp).

#include "sv_local.h"

#include <cfloat>
#include <cmath>
#include <cstring>

namespace qos
{

static uint8_t s_messageBuffer[MAX_MSGLEN];    // 0x1134C300
static uint8_t s_compressedBuffer[MAX_MSGLEN]; // 0x12B58328
static uint8_t s_archiveMessageBuffer[MAX_MSGLEN];

uint8_t *SV_MessageBuffer()
{
    return s_messageBuffer;
}

// ---------------------------------------------------------------------------------------------------------------------
// Visibility

struct SnapshotEntityNumbers
{
    int32_t count = 0;
    int32_t numbers[MAX_GENTITIES];

    void Add(int32_t number)
    {
        if (count != MAX_GENTITIES)
            numbers[count++] = number;
    }
};

// Farther than where the fog hides everything. jb_mp_s: 0x1026A690
static bool BoxDistSqrdExceeds(const float *absmin, const float *absmax, const float *org, float fogOpaqueDistSqrd)
{
    float distance = 0;
    for (int32_t i = 0; i < 3; ++i)
    {
        const float toMin = org[i] - absmin[i];
        const float toMax = org[i] - absmax[i];
        if (toMin * toMax > 0.0f) // outside in this direction
            distance += toMin * toMin <= toMax * toMax ? toMin * toMin : toMax * toMax;
    }
    return distance > fogOpaqueDistSqrd;
}

static float FogOpaqueDistSqrd() // 0: no fog
{
    const float distance = sv_game.fogOpaqueDistSqrd();
    return distance == FLT_MAX ? 0.0f : distance;
}

static bool IsClusterVisible(const uint8_t *pvs, int32_t cluster)
{
    return pvs[cluster >> 3] >> (cluster & 7) & 1;
}

static bool IsVisible(const CMEntityClusters &clusters, const uint8_t *pvs)
{
    if (!clusters.count)
        return false;
    for (int32_t i = 0; i < clusters.count; ++i)
    {
        if (IsClusterVisible(pvs, clusters.clusters[i]))
            return true;
    }
    if (!clusters.lastCluster)
        return false;
    // The clusters that had no place in the list, from its last one on. As in the DLL, when only the last cluster
    // is visible the entity is not, and when none is it is.
    int32_t cluster = clusters.clusters[clusters.count - 1];
    while (cluster <= clusters.lastCluster && !IsClusterVisible(pvs, cluster))
        ++cluster;
    return cluster != clusters.lastCluster;
}

// jb_mp_s: 0x102F1820
static void AddEntitiesVisibleFromPoint(const float *org, int32_t clientNum, SnapshotEntityNumbers *result)
{
    const int32_t cluster = sv_world.pointCluster(org);
    if (cluster < 0)
        return;
    const uint8_t *pvs = sv_world.clusterPVS(cluster);
    const float fog = FogOpaqueDistSqrd();

    for (int32_t i = 0; i < sv.entityCount; ++i)
    {
        svEntityHead_t *entity = SV_GentityNum(i);
        if (!entity->linked || i == clientNum) // the client itself is the player state
            continue;
        const bool hidden = entity->clientMask[clientNum >> 5] & 1 << (clientNum & 31);
        if (entity->broadcastTime)
        {
            if (entity->broadcastTime < 0 || entity->broadcastTime - svs->time >= 0)
            {
                if (!hidden)
                    result->Add(i);
                continue;
            }
            entity->broadcastTime = 0; // in this frame it is treated like one that is not hidden
        }
        else if (entity->svFlags & SVENT_NOCLIENT || hidden)
            continue;

        if (!(entity->svFlags & (SVENT_BROADCAST | SVENT_OBJECTIVE)))
        {
            // Unlike CoD4, an entity in no cluster goes to everybody (0x102F194B).
            const CMEntityClusters &clusters = sv_game.entityClusters(i);
            if (clusters.count)
            {
                if (!IsVisible(clusters, pvs))
                    continue;
                if (fog != 0.0f && BoxDistSqrdExceeds(entity->absmin, entity->absmax, org, fog))
                    continue;
            }
        }
        result->Add(i);
    }
}

// The same for a frame of the archive. jb_mp_s: 0x102F1610
static void AddCachedEntitiesVisibleFromPoint(
    const cachedSnapshot_t &frame, const float *org, int32_t clientNum, SnapshotEntityNumbers *result)
{
    const int32_t cluster = sv_world.pointCluster(org);
    if (cluster < 0)
        return;
    const uint8_t *pvs = sv_world.clusterPVS(cluster);
    const float fog = FogOpaqueDistSqrd();

    for (int32_t i = 0; i < frame.num_entities; ++i)
    {
        const archivedEntity_t &entity =
            svs->cachedSnapshotEntities[(frame.first_entity + i) % NUM_CACHED_ENTITIES];
        if (entity.clientMask[clientNum >> 5] & 1 << (clientNum & 31) || entity.s.number == clientNum)
            continue;
        if (!(entity.svFlags & (SVENT_BROADCAST | SVENT_OBJECTIVE)))
        {
            if (!sv_world.isBoxInPVS(entity.absmin, entity.absmax, pvs))
                continue;
            if (fog != 0.0f && BoxDistSqrdExceeds(entity.absmin, entity.absmax, org, fog))
                continue;
        }
        result->Add(i);
    }
}

// jb_mp_s: 0x102F46F0
bool SV_InSnapshot(const float *origin, int32_t entNum)
{
    const svEntityHead_t *entity = SV_GentityNum(entNum);
    if (!entity->linked)
        return false;
    if (entity->broadcastTime)
        return true;
    if (entity->svFlags & SVENT_NOCLIENT)
        return false;
    if (entity->svFlags & (SVENT_BROADCAST | SVENT_OBJECTIVE))
        return true;
    if (!IsVisible(sv_game.entityClusters(entNum), sv_world.clusterPVS(sv_world.pointCluster(origin))))
        return false;
    const float fog = sv_game.fogOpaqueDistSqrd();
    return fog == FLT_MAX || !BoxDistSqrdExceeds(entity->absmin, entity->absmax, origin, fog);
}

// ---------------------------------------------------------------------------------------------------------------------
// The archive

// jb_mp_s: 0x102F5A50
void SV_ResetArchive()
{
    svs->nextArchivedSnapshotFrames = 0;
    svs->nextArchivedSnapshotBuffer = 0;
    svs->nextCachedSnapshotEntities = 0;
    svs->nextCachedSnapshotClients = 0;
    svs->nextCachedSnapshotFrames = 0;
}

static void CountUp(int32_t *counter, const char *wrapped)
{
    if (++*counter >= COUNTER_LIMIT)
        Net_Error(NET_ERR_FATAL, "%s", wrapped);
}

// The player state that goes into the archive: without the hud elements of the present. false: a client that is no
// player. jb_mp_s: 0x102EE430
static bool GetPlayerStateForArchive(int32_t clientNum, playerState_t *ps)
{
    const playerState_t *current = sv_game.playerState(clientNum);
    if (!(current->otherFlags & 4))
    {
        memset(ps, 0, sizeof(*ps));
        return false;
    }
    *ps = *current;
    for (hudelem_t &elem : ps->hud.current)
    {
        if (elem.type == HE_TYPE_FREE)
            break;
        memset(&elem, 0, sizeof(elem));
    }
    return true;
}

static bool IsArchived(const svEntityHead_t *entity, int32_t entNum)
{
    if (!entity->linked)
        return false;
    if (entity->broadcastTime)
        return true;
    if (entity->svFlags & SVENT_NOCLIENT)
        return false;
    return entity->svFlags & (SVENT_BROADCAST | SVENT_OBJECTIVE) || sv_game.entityClusters(entNum).count;
}

static void GetArchivedEntity(const svEntityHead_t *entity, archivedEntity_t *to)
{
    to->s = entity->s;
    to->svFlags = entity->svFlags;
    if (entity->broadcastTime)
        to->svFlags |= SVENT_BROADCAST;
    memcpy(to->clientMask, entity->clientMask, sizeof(to->clientMask));
    memcpy(to->absmin, entity->absmin, sizeof(to->absmin));
    memcpy(to->absmax, entity->absmax, sizeof(to->absmax));
}

// Is what a cached frame points to still there?
static bool IsCached(const cachedSnapshot_t &frame)
{
    return frame.first_entity >= svs->nextCachedSnapshotEntities - NUM_CACHED_ENTITIES
        && frame.first_client >= svs->nextCachedSnapshotClients - NUM_CACHED_CLIENTS;
}

// The clients of this frame against those of an older one. jb_mp_s: in 0x102EE4E0
static void ArchiveClientsAsDelta(msg_t *msg, const SnapshotInfo_t &info, const cachedSnapshot_t &oldFrame)
{
    int32_t oldIndex = 0;
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        if (svs->clients[i].state < CS_CONNECTED)
            continue;
        const cachedClient_t *old = nullptr;
        while (oldIndex < oldFrame.num_clients)
        {
            const cachedClient_t &candidate =
                svs->cachedSnapshotClients[(oldFrame.first_client + oldIndex) % NUM_CACHED_CLIENTS];
            if (candidate.cs.clientIndex >= i)
            {
                old = candidate.cs.clientIndex == i ? &candidate : nullptr;
                break;
            }
            ++oldIndex; // has left
        }

        MSG_WriteDeltaClient(msg, svs->time, old ? &old->cs : nullptr, sv_game.clientState(i), true);
        static playerState_t ps;
        if (GetPlayerStateForArchive(i, &ps))
        {
            MSG_WriteBit1(msg);
            MSG_WriteDeltaPlayerstate(info, msg, svs->time, old && old->playerStateExists ? &old->ps : nullptr, &ps);
        }
        else
            MSG_WriteBit0(msg);
        if (old)
            ++oldIndex;
    }
}

// Every frame. Once a second one that needs no other; that one is put into the cache as well.
// jb_mp_s: 0x102EE4E0
void SV_ArchiveSnapshot(msg_t *msg)
{
    SnapshotInfo_t info = {};
    info.archived = true;
    info.clientArchive = sv_clientArchive.Enabled();

    const cachedSnapshot_t *oldFrame = nullptr;
    const int32_t first =
        svs->nextCachedSnapshotFrames < NUM_CACHED_FRAMES ? 0 : svs->nextCachedSnapshotFrames - NUM_CACHED_FRAMES;
    for (int32_t i = svs->nextCachedSnapshotFrames - 1; i >= first; --i)
    {
        const cachedSnapshot_t &frame = svs->cachedSnapshotFrames[i % NUM_CACHED_FRAMES];
        if (frame.archivedFrame >= svs->nextArchivedSnapshotFrames - sv_fps.Int() && !frame.usesDelta)
        {
            if (IsCached(frame))
                oldFrame = &frame;
            break;
        }
    }

    if (oldFrame)
    {
        MSG_WriteBit0(msg);
        MSG_WriteLong(msg, oldFrame->archivedFrame);
        MSG_WriteLong(msg, svs->time);
        MSG_ClearLastReferencedEntity(msg);
        ArchiveClientsAsDelta(msg, info, *oldFrame);
        MSG_WriteBit0(msg);
        MSG_ClearLastReferencedEntity(msg);
        for (int32_t i = 0; i < sv.entityCount; ++i)
        {
            const svEntityHead_t *entity = SV_GentityNum(i);
            if (!IsArchived(entity, i))
                continue;
            archivedEntity_t archived;
            GetArchivedEntity(entity, &archived);
            MSG_WriteDeltaArchivedEntity(msg, svs->time, &sv.svEntities[entity->s.number].baseline, &archived);
        }
    }
    else
    {
        MSG_WriteBit1(msg);
        MSG_WriteLong(msg, svs->time);
        cachedSnapshot_t &frame = svs->cachedSnapshotFrames[svs->nextCachedSnapshotFrames % NUM_CACHED_FRAMES];
        frame.archivedFrame = svs->nextArchivedSnapshotFrames;
        frame.time = svs->time;
        frame.num_entities = 0;
        frame.first_entity = svs->nextCachedSnapshotEntities;
        frame.num_clients = 0;
        frame.first_client = svs->nextCachedSnapshotClients;
        frame.usesDelta = 0;

        MSG_ClearLastReferencedEntity(msg);
        for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
        {
            if (svs->clients[i].state < CS_CONNECTED)
                continue;
            cachedClient_t &cached =
                svs->cachedSnapshotClients[svs->nextCachedSnapshotClients % NUM_CACHED_CLIENTS];
            cached.cs = *sv_game.clientState(i);
            MSG_WriteDeltaClient(msg, svs->time, nullptr, &cached.cs, true);
            cached.playerStateExists = GetPlayerStateForArchive(i, &cached.ps);
            if (cached.playerStateExists)
            {
                MSG_WriteBit1(msg);
                MSG_WriteDeltaPlayerstate(info, msg, svs->time, nullptr, &cached.ps);
            }
            else
                MSG_WriteBit0(msg);
            CountUp(&svs->nextCachedSnapshotClients, "\025svsHeader.nextCachedSnapshotClients wrapped");
            ++frame.num_clients;
        }
        MSG_WriteBit0(msg);

        MSG_ClearLastReferencedEntity(msg);
        for (int32_t i = 0; i < sv.entityCount; ++i)
        {
            const svEntityHead_t *entity = SV_GentityNum(i);
            if (!IsArchived(entity, i))
                continue;
            archivedEntity_t &cached =
                svs->cachedSnapshotEntities[svs->nextCachedSnapshotEntities % NUM_CACHED_ENTITIES];
            GetArchivedEntity(entity, &cached);
            MSG_WriteDeltaArchivedEntity(msg, svs->time, &sv.svEntities[entity->s.number].baseline, &cached);
            CountUp(&svs->nextCachedSnapshotEntities, "\025svsHeader.nextCachedSnapshotEntities wrapped");
            ++frame.num_entities;
        }
        CountUp(&svs->nextCachedSnapshotFrames, "\025svsHeader.nextCachedSnapshotFrames wrapped");
    }
    MSG_WriteEntityIndex(msg, ENTITYNUM_NONE, GENTITYNUM_BITS);
}

static void StoreArchivedMessage(const msg_t &msg) // in 0x102F39A0
{
    svs->archivedSnapshotFrames[svs->nextArchivedSnapshotFrames % NUM_ARCHIVED_FRAMES] = {
        svs->nextArchivedSnapshotBuffer, msg.cursize};
    const int32_t start = svs->nextArchivedSnapshotBuffer % ARCHIVE_BUFFER_SIZE;
    const int32_t toEnd = ARCHIVE_BUFFER_SIZE - start < msg.cursize ? ARCHIVE_BUFFER_SIZE - start : msg.cursize;
    memcpy(svs->archivedSnapshotBuffer + start, msg.data, toEnd);
    memcpy(svs->archivedSnapshotBuffer, msg.data + toEnd, msg.cursize - toEnd);
    svs->nextArchivedSnapshotBuffer += msg.cursize;
    if (svs->nextArchivedSnapshotBuffer >= COUNTER_LIMIT)
        Net_Error(NET_ERR_FATAL, "\025svs.nextArchivedSnapshotBuffer wrapped");
    CountUp(&svs->nextArchivedSnapshotFrames, "\025svs.nextArchivedSnapshotFrames wrapped");
}

static void CheckArchiveMessage(const msg_t &msg)
{
    if (msg.overflowed)
        Net_Error(NET_ERR_DROP, "\025SV_GetCachedSnapshot: end of message");
}

// jb_mp_s: 0x102F1F10
static const cachedSnapshot_t *GetCachedSnapshotInternal(int32_t archivedFrame)
{
    const archivedSnapshot_s &stored = svs->archivedSnapshotFrames[archivedFrame % NUM_ARCHIVED_FRAMES];
    if (stored.start < svs->nextArchivedSnapshotBuffer - ARCHIVE_BUFFER_SIZE)
        return nullptr;

    const int32_t firstCached =
        svs->nextCachedSnapshotFrames < NUM_CACHED_FRAMES ? 0 : svs->nextCachedSnapshotFrames - NUM_CACHED_FRAMES;
    for (int32_t i = svs->nextCachedSnapshotFrames - 1; i >= firstCached; --i)
    {
        const cachedSnapshot_t &frame = svs->cachedSnapshotFrames[i % NUM_CACHED_FRAMES];
        if (frame.archivedFrame == archivedFrame)
        {
            if (IsCached(frame))
                return &frame;
            break;
        }
    }

    msg_t msg;
    const int32_t start = stored.start % ARCHIVE_BUFFER_SIZE;
    const int32_t toEnd = ARCHIVE_BUFFER_SIZE - start;
    if (stored.size > toEnd)
    {
        MSG_InitReadOnlySplit(&msg, svs->archivedSnapshotBuffer + start, toEnd, svs->archivedSnapshotBuffer,
            stored.size - toEnd);
    }
    else
        MSG_InitReadOnly(&msg, svs->archivedSnapshotBuffer + start, stored.size);
    MSG_BeginReading(&msg);

    const cachedSnapshot_t *oldFrame = nullptr;
    if (!MSG_ReadBit(&msg))
    {
        const int32_t oldArchivedFrame = MSG_ReadLong(&msg);
        if (oldArchivedFrame < svs->nextArchivedSnapshotFrames - NUM_ARCHIVED_FRAMES
            || svs->archivedSnapshotFrames[oldArchivedFrame % NUM_ARCHIVED_FRAMES].start
                < svs->nextArchivedSnapshotBuffer - ARCHIVE_BUFFER_SIZE)
            return nullptr;
        oldFrame = GetCachedSnapshotInternal(oldArchivedFrame);
        if (!oldFrame)
            return nullptr;
    }

    cachedSnapshot_t &frame = svs->cachedSnapshotFrames[svs->nextCachedSnapshotFrames % NUM_CACHED_FRAMES];
    frame.archivedFrame = archivedFrame;
    frame.num_entities = 0;
    frame.first_entity = svs->nextCachedSnapshotEntities;
    frame.num_clients = 0;
    frame.first_client = svs->nextCachedSnapshotClients;
    frame.usesDelta = oldFrame != nullptr;
    frame.time = MSG_ReadLong(&msg);

    int32_t oldIndex = 0;
    MSG_ClearLastReferencedEntity(&msg);
    while (MSG_ReadBit(&msg) == 1)
    {
        const int32_t clientNum = MSG_ReadEntityIndex(&msg, MSG_ClientNumBits());
        CheckArchiveMessage(msg);
        const cachedClient_t *old = nullptr;
        for (; oldFrame && oldIndex < oldFrame->num_clients; ++oldIndex)
        {
            const cachedClient_t &candidate =
                svs->cachedSnapshotClients[(oldFrame->first_client + oldIndex) % NUM_CACHED_CLIENTS];
            if (candidate.cs.clientIndex >= clientNum)
            {
                old = candidate.cs.clientIndex == clientNum ? &candidate : nullptr;
                break;
            }
        }

        cachedClient_t &cached = svs->cachedSnapshotClients[svs->nextCachedSnapshotClients % NUM_CACHED_CLIENTS];
        MSG_ReadDeltaClient(&msg, frame.time, old ? &old->cs : nullptr, &cached.cs, clientNum);
        cached.playerStateExists = MSG_ReadBit(&msg);
        if (cached.playerStateExists)
        {
            MSG_ReadDeltaPlayerstate(&msg, frame.time, old && old->playerStateExists ? &old->ps : nullptr,
                &cached.ps, false, nullptr, nullptr);
        }
        CountUp(&svs->nextCachedSnapshotClients, "\025svs.nextCachedSnapshotClients wrapped");
        ++frame.num_clients;
        if (old)
            ++oldIndex;
    }

    MSG_ClearLastReferencedEntity(&msg);
    for (;;)
    {
        const int32_t entNum = MSG_ReadEntityIndex(&msg, GENTITYNUM_BITS);
        if (entNum == ENTITYNUM_NONE)
            break;
        CheckArchiveMessage(msg);
        archivedEntity_t &cached =
            svs->cachedSnapshotEntities[svs->nextCachedSnapshotEntities % NUM_CACHED_ENTITIES];
        MSG_ReadDeltaArchivedEntity(
            &msg, frame.time, &sv.svEntities[entNum & (MAX_GENTITIES - 1)].baseline, &cached, entNum);
        CountUp(&svs->nextCachedSnapshotEntities, "\025svs.nextCachedSnapshotEntities wrapped");
        ++frame.num_entities;
    }
    CountUp(&svs->nextCachedSnapshotFrames, "\025svs.nextCachedSnapshotFrames wrapped");
    return &frame;
}

// The frame that is this many ms old, or the next one there is. Without one the time becomes 0.
// jb_mp_s: 0x102F2910
static const cachedSnapshot_t *GetCachedSnapshot(int32_t *archiveTime)
{
    if (*archiveTime <= 0)
        return nullptr;
    const int32_t fps = sv_fps.Int();
    const int32_t newest = svs->nextArchivedSnapshotFrames;
    int32_t frame = newest - *archiveTime * fps / 1000;
    if (frame < newest - NUM_ARCHIVED_FRAMES)
    {
        frame = newest - NUM_ARCHIVED_FRAMES;
        *archiveTime = 1000 * (newest - frame) / fps;
    }
    if (frame < 0)
    {
        frame = 0;
        *archiveTime = 1000 * newest / fps;
    }
    for (; frame < newest; ++frame)
    {
        if (const cachedSnapshot_t *cached = GetCachedSnapshotInternal(frame))
            return cached;
    }
    *archiveTime = 0;
    return nullptr;
}

static void MoveTime(int32_t *time, int32_t offset)
{
    if (*time)
        *time += offset;
}

// jb_mp_s: 0x102F1420, 0x10194270
bool SV_GetCurrentClientInfo(int32_t clientNum, playerState_t *ps, clientState_t *cs)
{
    if (svs->clients[clientNum].state != CS_ACTIVE)
        return false;
    const playerState_t *current = sv_game.playerState(clientNum);
    if (!(current->otherFlags & 4))
        return false;
    *ps = *current;
    memset(ps->hud.current, 0, sizeof(ps->hud.current));
    *cs = *sv_game.clientState(clientNum);
    return true;
}

// jb_mp_s: 0x102F3010
bool SV_GetArchivedClientInfo(int32_t clientNum, int32_t *archiveTime, playerState_t *ps, clientState_t *cs)
{
    const cachedSnapshot_t *frame = GetCachedSnapshot(archiveTime);
    if (!frame)
        return *archiveTime <= 0 && SV_GetCurrentClientInfo(clientNum, ps, cs);

    const cachedClient_t *client = nullptr;
    for (int32_t i = 0; i < frame->num_clients && !client; ++i)
    {
        const cachedClient_t &candidate =
            svs->cachedSnapshotClients[(frame->first_client + i) % NUM_CACHED_CLIENTS];
        if (candidate.cs.clientIndex == clientNum)
            client = &candidate;
    }
    if (!client || !client->playerStateExists)
        return false;

    // Times are moved to the present, so that what happened then happens now.
    const int32_t offset = svs->time - frame->time;
    *ps = client->ps;
    *cs = client->cs;
    MoveTime(&ps->commandTime, offset);
    MoveTime(&ps->pm_time, offset);
    MoveTime(&ps->foliageSoundTime, offset);
    MoveTime(&ps->jumpTime, offset);
    MoveTime(&ps->viewHeightLerpTime, offset);
    MoveTime(&ps->shellshockTime, offset);
    for (hudelem_t &elem : ps->hud.archival)
    {
        if (elem.type == HE_TYPE_FREE)
            break;
        MoveTime(&elem.time, offset);
        if (elem.fadeStartTime)
        {
            elem.fadeStartTime += offset;
            if (elem.fadeStartTime > svs->time)
                elem.fadeStartTime = svs->time;
        }
        MoveTime(&elem.scaleStartTime, offset);
        MoveTime(&elem.moveStartTime, offset);
    }
    ps->deltaTime += offset;
    return true;
}

// Where a player was, between two frames of the archive. jb_mp_s: 0x102F3180
bool SV_GetClientPositionAtTime(int32_t clientNum, int32_t gametime, float *position)
{
    static playerState_t ps;
    clientState_t cs;
    const int32_t frameTime = 1000 / sv_fps.Int();
    const int32_t wanted = svs->time - gametime;
    int32_t offset = 0;
    int32_t startOffset = 0;
    float start[3] = {};
    const int32_t maxFrames = 500 / frameTime + 1;
    for (int32_t i = 0; i < maxFrames; ++i, offset += frameTime)
    {
        if (!SV_GetArchivedClientInfo(clientNum, &offset, &ps, &cs))
            continue;
        if (ps.stats[STAT_HEALTH] <= 0 || !(ps.otherFlags & 4) || ps.eFlags & EF_TELEPORT_BIT)
            return false;
        if (offset < wanted)
        {
            memcpy(start, ps.origin, sizeof(start));
            startOffset = offset;
            continue;
        }
        if (offset == wanted)
        {
            memcpy(position, ps.origin, sizeof(ps.origin));
            return true;
        }
        const float fraction = startOffset == offset
            ? 1.0f
            : static_cast<float>(offset - wanted) / static_cast<float>(offset - startOffset);
        for (int32_t axis = 0; axis < 3; ++axis)
            position[axis] = (start[axis] - ps.origin[axis]) * fraction + ps.origin[axis];
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Building a snapshot

// jb_mp_s: 0x10273FA0
static void AddLeanToPosition(float *position, float viewYaw, float leanFraction, float viewRoll, float leanDistance)
{
    if (leanFraction == 0.0f)
        return;
    const float lean = (2.0f - fabsf(leanFraction)) * leanFraction;
    const float toRadians = 0.017453292f;
    const float yaw = viewYaw * toRadians;
    const float roll = lean * viewRoll * toRadians;
    const float right[3] = {sinf(yaw) * cosf(roll), -cosf(yaw) * cosf(roll), -sinf(roll)};
    for (int32_t i = 0; i < 3; ++i)
        position[i] += right[i] * lean * leanDistance;
}

static clientSnapshot_t &CurrentFrame(client_t *client)
{
    return client->frames[client->netchan.outgoingSequence & (PACKET_BACKUP - 1)];
}

// jb_mp_s: 0x102F2B90
static void SV_BuildClientSnapshot(client_t *client)
{
    clientSnapshot_t &frame = CurrentFrame(client);
    frame.num_entities = 0;
    frame.num_clients = 0;
    if (!client->gentity || client->state == CS_ZOMBIE)
        return;
    frame.first_entity = svs->nextSnapshotEntities;
    frame.first_client = svs->nextSnapshotClients;
    if (sv.state != SS_GAME)
        return;

    const int32_t clientNum = ClientNum(client);
    int32_t archiveTime = sv_game.getArchiveTime(clientNum);
    const cachedSnapshot_t *cached = GetCachedSnapshot(&archiveTime);
    sv_game.setArchiveTime(clientNum, archiveTime);

    frame.ps = *sv_game.playerState(clientNum);
    const int32_t viewer = frame.ps.clientNum; // who a spectator follows
    if (static_cast<uint32_t>(viewer) >= MAX_GENTITIES)
        Net_Error(NET_ERR_DROP, "\025SV_BuildClientSnapshot: bad gEnt");
    float org[3] = {frame.ps.origin[0], frame.ps.origin[1], frame.ps.origin[2] + frame.ps.viewHeightCurrent};
    AddLeanToPosition(org, frame.ps.viewangles[1], frame.ps.leanf, 16.0f, 20.0f);

    static SnapshotEntityNumbers visible;
    visible.count = 0;
    const auto addEntity = [&](const entityState_t &state) -> entityState_t & {
        entityState_t &to = svs->snapshotEntities[svs->nextSnapshotEntities % svs->numSnapshotEntities];
        to = state;
        CountUp(&svs->nextSnapshotEntities, "\025svs.nextSnapshotEntities wrapped");
        ++frame.num_entities;
        return to;
    };
    const auto addClient = [&](const clientState_t &state) {
        svs->snapshotClients[svs->nextSnapshotClients % svs->numSnapshotClients] = state;
        CountUp(&svs->nextSnapshotClients, "\025svs.nextSnapshotClients wrapped");
        ++frame.num_clients;
    };

    if (cached)
    {
        const int32_t offset = svs->time - cached->time;
        AddCachedEntitiesVisibleFromPoint(*cached, org, viewer, &visible);
        for (int32_t i = 0; i < visible.count; ++i)
        {
            entityState_t &state = addEntity(
                svs->cachedSnapshotEntities[(cached->first_entity + visible.numbers[i]) % NUM_CACHED_ENTITIES].s);
            MoveTime(&state.lerp.pos.trTime, offset);
            MoveTime(&state.lerp.apos.trTime, offset);
            MoveTime(&state.time2, offset);
            if (state.eType == ET_MISSILE || state.eType == ET_GENERAL || state.eType == ET_EVENTS + EV_CUSTOM_EXPLODE)
                state.lerp.u.anonymous.data[0] += offset;
        }
        for (int32_t i = 0; i < cached->num_clients; ++i)
            addClient(svs->cachedSnapshotClients[(cached->first_client + i) % NUM_CACHED_CLIENTS].cs);
        return;
    }

    AddEntitiesVisibleFromPoint(org, viewer, &visible);
    for (int32_t i = 0; i < visible.count; ++i)
        addEntity(SV_GentityNum(visible.numbers[i])->s);
    for (int32_t i = 0; i < sv_maxclients.Int(); ++i)
    {
        if (svs->clients[i].state < CS_CONNECTED)
            continue;
        const clientState_t *state = sv_game.clientState(i);
        if (state->clientIndex == i)
            addClient(*state);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Writing it

// jb_mp_s: 0x102F1D00
static void EmitPacketEntities(msg_t *msg, int32_t fromCount, int32_t fromFirst, int32_t toCount, int32_t toFirst)
{
    MSG_ClearLastReferencedEntity(msg);
    int32_t oldIndex = 0;
    int32_t newIndex = 0;
    while (newIndex < toCount || oldIndex < fromCount)
    {
        const entityState_t *newEntity = newIndex < toCount
            ? &svs->snapshotEntities[(toFirst + newIndex) % svs->numSnapshotEntities]
            : nullptr;
        const entityState_t *oldEntity = oldIndex < fromCount
            ? &svs->snapshotEntities[(fromFirst + oldIndex) % svs->numSnapshotEntities]
            : nullptr;
        const int32_t newNumber = newEntity ? newEntity->number : 9999;
        const int32_t oldNumber = oldEntity ? oldEntity->number : 9999;
        if (newNumber == oldNumber)
        {
            MSG_WriteEntity(msg, svs->time, oldEntity, newEntity, false);
            ++oldIndex;
            ++newIndex;
        }
        else if (newNumber < oldNumber)
        {
            MSG_WriteEntity(msg, svs->time, &sv.svEntities[newNumber].baseline.s, newEntity, true);
            ++newIndex;
        }
        else
        {
            MSG_WriteEntity(msg, svs->time, oldEntity, nullptr, true);
            ++oldIndex;
        }
    }
    MSG_WriteEntityIndex(msg, ENTITYNUM_NONE, GENTITYNUM_BITS);
}

// jb_mp_s: 0x102F3370
static void EmitPacketClients(msg_t *msg, client_t *client, int32_t fromCount, int32_t fromFirst, int32_t toCount,
    int32_t toFirst)
{
    MSG_ClearLastReferencedEntity(msg);
    int32_t oldIndex = 0;
    int32_t newIndex = 0;
    while (newIndex < toCount || oldIndex < fromCount)
    {
        const clientState_t *newClient = newIndex < toCount
            ? &svs->snapshotClients[(toFirst + newIndex) % svs->numSnapshotClients]
            : nullptr;
        const clientState_t *oldClient = oldIndex < fromCount
            ? &svs->snapshotClients[(fromFirst + oldIndex) % svs->numSnapshotClients]
            : nullptr;
        const int32_t newNumber = newClient ? newClient->clientIndex : 9999;
        const int32_t oldNumber = oldClient ? oldClient->clientIndex : 9999;
        if (newNumber == oldNumber)
        {
            MSG_WriteDeltaClient(msg, svs->time, oldClient, newClient, false);
            ++oldIndex;
            ++newIndex;
        }
        else if (newNumber < oldNumber)
        {
            MSG_WriteDeltaClient(msg, svs->time, nullptr, newClient, true);
            ++newIndex;
        }
        else
        {
            if (oldNumber <= msg->lastEntityRef)
            {
                Net_PrintWarning(NET_CHANNEL_SERVER,
                    "** Client index LE msg->lastEntityRef:\n"
                    "**   lastEntityRef is %d  clientIndex is %d\n"
                    "**   newnum %d  oldnum %d  from_num_clients %d  to_num_clients %d\n"
                    "**   from_first_client %d  to_first_client %d  numSnapshotClients %d\n",
                    msg->lastEntityRef, oldNumber, newNumber, oldNumber, fromCount, toCount, fromFirst, toFirst,
                    svs->numSnapshotClients);
                MSG_WriteBit0(msg);
                SV_DropClient(client, "EXE_TRANSMITERROR", true);
                return;
            }
            MSG_WriteDeltaClient(msg, svs->time, oldClient, nullptr, true);
            ++oldIndex;
        }
    }
    MSG_WriteBit0(msg);
}

// jb_mp_s: 0x102F3700
void SV_WriteSnapshotToClient(client_t *client, msg_t *msg)
{
    SnapshotInfo_t info = {};
    memcpy(info.predictedOrigin, client->predictedOrigin, sizeof(info.predictedOrigin));
    info.predictedOriginServerTime = client->predictedOriginServerTime;
    info.archived = false;
    info.clientArchive = sv_clientArchive.Enabled();

    clientSnapshot_t &frame = CurrentFrame(client);
    frame.serverTime = svs->time;

    const clientSnapshot_t *oldFrame = nullptr;
    int32_t lastFrame = 0;
    if (client->deltaMessage > 0 && client->state == CS_ACTIVE)
    {
        lastFrame = client->netchan.outgoingSequence - client->deltaMessage;
        if (lastFrame >= PACKET_BACKUP - 3)
            Net_DPrintf(NET_CHANNEL_SERVER, "%s: Delta request from out of date packet.\n", client->name);
        else
        {
            const clientSnapshot_t &candidate = client->frames[client->deltaMessage & (PACKET_BACKUP - 1)];
            const int32_t oldestEntity = svs->nextSnapshotEntities - svs->numSnapshotEntities;
            if (candidate.first_entity >= oldestEntity)
                oldFrame = &candidate;
            else
            {
                Net_PrintWarning(NET_CHANNEL_SERVER,
                    "%s: Delta request from out of date entities - delta against entity %i, oldest is %i, current is "
                    "%i.  Their old snapshot had %i entities in it\n",
                    client->name, candidate.first_entity, oldestEntity, svs->nextSnapshotEntities,
                    candidate.num_entities);
            }
        }
    }
    if (!oldFrame)
        lastFrame = 0;

    MSG_WriteByte(msg, svc_snapshot);
    MSG_WriteLong(msg, svs->time);
    MSG_WriteByte(msg, lastFrame);
    int32_t snapFlags = svs->snapFlagServerBit;
    if (client->rateDelayed)
        snapFlags |= SNAPFLAG_RATE_DELAYED;
    // A client that is dropped keeps what it was.
    if (client->state == CS_ACTIVE)
        client->sendAsActive = 1;
    else if (client->state != CS_ZOMBIE)
        client->sendAsActive = 0;
    if (!client->sendAsActive)
        snapFlags |= SNAPFLAG_NOT_ACTIVE;
    MSG_WriteByte(msg, snapFlags);

    MSG_WriteDeltaPlayerstate(info, msg, svs->time, oldFrame ? &oldFrame->ps : nullptr, &frame.ps);
    EmitPacketEntities(msg, oldFrame ? oldFrame->num_entities : 0, oldFrame ? oldFrame->first_entity : 0,
        frame.num_entities, frame.first_entity);
    EmitPacketClients(msg, client, oldFrame ? oldFrame->num_clients : 0, oldFrame ? oldFrame->first_client : 0,
        frame.num_clients, frame.first_client);
    for (int32_t i = 0; i < sv_padPackets.Int(); ++i)
        MSG_WriteByte(msg, svc_nop);
}

// ---------------------------------------------------------------------------------------------------------------------
// Sending

static void WriteServerCommand(msg_t *msg, client_t *client, int32_t sequence)
{
    MSG_WriteByte(msg, svc_serverCommand);
    MSG_WriteLong(msg, sequence);
    MSG_WriteString(msg, client->reliableCommandInfo[sequence & (MAX_RELIABLE_COMMANDS - 1)].cmd);
}

// All commands the client has not acknowledged. jb_mp_s: 0x102F1BA0
void SV_UpdateServerCommandsToClient(client_t *client, msg_t *msg)
{
    const int32_t first = client->reliableAcknowledge + 1;
    const bool debug = sv_debugReliableCmds.Enabled();
    if (first < client->reliableSequence && debug)
    {
        Net_Printf(NET_CHANNEL_SERVER, "Client %s has the following un-ack'd reliable commands:\n", client->name);
    }
    for (int32_t i = first; i <= client->reliableSequence; ++i)
    {
        WriteServerCommand(msg, client, i);
        if (debug)
        {
            Net_Printf(NET_CHANNEL_SERVER, "%i: %s\n", i - client->reliableAcknowledge - 1,
                client->reliableCommandInfo[i & (MAX_RELIABLE_COMMANDS - 1)].cmd);
        }
    }
    client->reliableSent = client->reliableSequence;
}

// As many as fit. jb_mp_s: 0x102F1AF0
static void WriteServerCommandsUntilFull(client_t *client, msg_t *msg)
{
    int32_t i = client->reliableAcknowledge + 1;
    for (; i <= client->reliableSequence; ++i)
    {
        const char *command = client->reliableCommandInfo[i & (MAX_RELIABLE_COMMANDS - 1)].cmd;
        if (msg->cursize + static_cast<int32_t>(strlen(command)) + 6 >= MAX_MSGLEN)
            break;
        WriteServerCommand(msg, client, i);
    }
    if (i - 1 > client->reliableSent)
        client->reliableSent = i - 1;
}

// jb_mp_s: 0x102F1A60
static void PrintUnacknowledgedCommands(const client_t *client)
{
    Net_Printf(NET_CHANNEL_SERVER, "-- Unacknowledged Server Commands for client %i:%s --\n", ClientNum(client),
        client->name);
    for (int32_t i = client->reliableAcknowledge + 1; i <= client->reliableSequence; ++i)
    {
        const svscmd_info_t &info = client->reliableCommandInfo[i & (MAX_RELIABLE_COMMANDS - 1)];
        Net_Printf(NET_CHANNEL_SERVER, "cmd %5d: %8d: %s\n", i, info.time, info.cmd);
    }
    Net_Printf(NET_CHANNEL_SERVER, "----------");
}

// The time a message takes at the client's rate, so that the next one is not sent too early.
// jb_mp_s: 0x102F1E80
static int32_t RateMsec(const client_t *client, int32_t messageSize)
{
    if (messageSize > 1500)
        messageSize = 1500;
    int32_t rate = client->rate;
    if (sv_maxRate.Int())
    {
        if (sv_maxRate.Int() < 1000)
            sv_maxRate.Set(1000);
        if (sv_maxRate.Int() < rate)
            rate = sv_maxRate.Int();
    }
    const int32_t msec = 1000 * (messageSize + 64) / rate;
    if (sv_debugRate.Enabled())
    {
        Net_Printf(NET_CHANNEL_SERVER, "It would take %ims to send %i bytes to client %s (rate %i)\n", msec,
            messageSize, client->name, rate);
    }
    return msec;
}

// The frame of the message that comes after the last fragment starts empty. jb_mp_s: 0x102F41D0, 0x102F4230
static void ResetFrameAfterMessage(client_t *client)
{
    if (client->netchan.unsentFragments)
        return;
    clientSnapshot_t &frame = CurrentFrame(client);
    memset(&frame, 0, sizeof(frame));
    frame.first_entity = svs->nextSnapshotEntities;
    frame.first_client = svs->nextSnapshotClients;
}

bool SV_Netchan_TransmitNextFragment(client_t *client)
{
    const bool sent = Netchan_TransmitNextFragment(&client->netchan);
    ResetFrameAfterMessage(client);
    return sent;
}

// jb_mp_s: 0x102F29B0
static void TransmitMessage(msg_t *msg, client_t *client)
{
    memcpy(s_compressedBuffer, msg->data, 4); // the last client command is not compressed
    const int32_t compressed = MSG_WriteBitsCompress(
        msg->data + 4, msg->cursize - 4, s_compressedBuffer + 4, sizeof(s_compressedBuffer) - 4);
    if (compressed < 0)
    {
        // SUQOS: DEVIATION - a message that grows by the compression would go behind the DLL's buffer.
        SV_DropClient(client, "EXE_SERVERMESSAGEOVERFLOW", true);
        return;
    }
    const int32_t size = compressed + 4;
    if (client->dropReason)
        SV_DropClient(client, client->dropReason, true);

    clientSnapshot_t &frame = CurrentFrame(client);
    frame.messageSize = size;
    frame.messageSent = net_host.milliseconds();
    frame.messageAcked = -1;

    const bool sent = Netchan_Transmit(&client->netchan, {s_compressedBuffer, static_cast<size_t>(size)});
    ResetFrameAfterMessage(client);
    const netadr_t &adr = client->netchan.remoteAddress;
    if (!sent && client->state != CS_FREE && adr.type != NA_BOT)
        SV_DropClient(client, "EXE_TRANSMITERROR", false);

    if (adr.type == NA_LOOPBACK || Sys_IsLANAddress(adr))
    {
        client->nextSnapshotTime = svs->time - 1; // every frame
        return;
    }
    int32_t msec = RateMsec(client, size);
    client->rateDelayed = msec >= client->snapshotMsec;
    if (!client->rateDelayed)
        msec = client->snapshotMsec;
    client->nextSnapshotTime = svs->time + msec;
    // A client that loads needs no more than one message a second.
    if (client->state != CS_ACTIVE && !client->downloadName[0] && client->nextSnapshotTime < svs->time + 1000)
        client->nextSnapshotTime = svs->time + 1000;
    sv.bpsTotalBytes += size;
}

// jb_mp_s: 0x102F3550
void SV_SendMessageToClient(msg_t *msg, client_t *client)
{
    MSG_WriteByte(msg, svc_EOF);
    if (msg->overflowed)
    {
        Net_PrintWarning(NET_CHANNEL_SERVER, "WARNING: msg overflowed for %s, trying to recover\n", client->name);
        if (client->state == CS_ACTIVE || client->state == CS_ZOMBIE)
        {
            // Without the snapshot.
            PrintUnacknowledgedCommands(client);
            MSG_Init(msg, s_messageBuffer, MAX_MSGLEN);
            MSG_WriteLong(msg, client->lastClientCommand);
            WriteServerCommandsUntilFull(client, msg);
            MSG_WriteByte(msg, svc_EOF);
        }
        if (msg->overflowed)
        {
            Net_PrintWarning(NET_CHANNEL_SERVER, "WARNING: client disconnected for msg overflow: %s\n", client->name);
            NET_OutOfBandPrint(NS_SERVER, client->netchan.remoteAddress, "disconnect");
            SV_DropClient(client, "EXE_SERVERMESSAGEOVERFLOW", true);
        }
    }
    if (client->netchan.remoteAddress.type != NA_LOOPBACK)
        sv.ubpsTotalBytes += msg->cursize;
    TransmitMessage(msg, client);
}

// sv_showAverageBPS. jb_mp_s: in 0x102F39A0
static void ShowAverageBPS(int32_t clientCount)
{
    const auto push = [](int32_t (&window)[BPS_WINDOW_COUNT], int32_t value) {
        memmove(&window[0], &window[1], sizeof(window) - sizeof(window[0]));
        window[BPS_WINDOW_COUNT - 1] = value;
        float total = 0;
        for (const int32_t bytes : window)
            total += static_cast<float>(bytes);
        return total / BPS_WINDOW_COUNT;
    };
    const float bps = push(sv.bpsWindow, sv.bpsTotalBytes);
    const float ubps = push(sv.ubpsWindow, sv.ubpsTotalBytes);
    if (sv.bpsTotalBytes >= sv.bpsMaxBytes)
        sv.bpsMaxBytes = sv.bpsTotalBytes;
    if (sv.ubpsTotalBytes >= sv.ubpsMaxBytes)
        sv.ubpsMaxBytes = sv.ubpsTotalBytes;
    if (++sv.bpsWindowSteps < BPS_WINDOW_COUNT)
        return;
    sv.bpsWindowSteps = 0;
    const float compression = (1.0f - bps / ubps) * 100.0f;
    sv.ucompAve += compression;
    ++sv.ucompNum;
    Net_DPrintf(NET_CHANNEL_SERVER,
        "bpspc(%2.0f) bps(%2.0f) pk(%i) ubps(%2.0f) upk(%i) cr(%2.2f) acr(%2.2f)\n",
        bps / static_cast<float>(clientCount), bps, sv.bpsMaxBytes, ubps, sv.ubpsMaxBytes, compression,
        sv.ucompAve / static_cast<float>(sv.ucompNum));
}

// jb_mp_s: 0x102F39A0
void SV_SendClientMessages()
{
    sv.bpsTotalBytes = 0;
    sv.ubpsTotalBytes = 0;
    int32_t clientCount = 0;
    bool built[MAX_CLIENTS] = {};
    const int32_t maxClients = sv_maxclients.Int();
    const auto getsSnapshot = [](const client_t &client) {
        return client.state == CS_ACTIVE || client.state == CS_ZOMBIE;
    };

    for (int32_t i = 0; i < maxClients; ++i)
    {
        client_t *client = &svs->clients[i];
        if (client->state == CS_FREE || svs->time < client->nextSnapshotTime)
            continue;
        ++clientCount;
        if (client->netchan.unsentFragments)
        {
            // One fragment at a time.
            client->nextSnapshotTime =
                svs->time + RateMsec(client, client->netchan.unsentLength - client->netchan.unsentFragmentStart);
            if (!SV_Netchan_TransmitNextFragment(client) && client->netchan.remoteAddress.type != NA_BOT)
                SV_DropClient(client, "EXE_TRANSMITERROR", false);
            continue;
        }
        built[i] = true;
        if (getsSnapshot(*client))
            SV_BuildClientSnapshot(client);
    }

    for (int32_t i = 0; i < maxClients; ++i)
    {
        if (!built[i])
            continue;
        client_t *client = &svs->clients[i];
        msg_t msg;
        MSG_Init(&msg, s_messageBuffer, MAX_MSGLEN);
        MSG_WriteLong(&msg, client->lastClientCommand);
        if (getsSnapshot(*client))
        {
            SV_UpdateServerCommandsToClient(client, &msg);
            SV_WriteSnapshotToClient(client, &msg);
        }
        SV_SendMessageToClient(&msg, client);
    }

    if (sv_showAverageBPS.Enabled() && clientCount > 0)
        ShowAverageBPS(clientCount);

    if (sv.state != SS_GAME)
        return;
    msg_t msg;
    MSG_Init(&msg, s_archiveMessageBuffer, sizeof(s_archiveMessageBuffer));
    SV_ArchiveSnapshot(&msg);
    if (msg.overflowed)
        Net_DPrintf(NET_CHANNEL_SERVER, "SV_ArchiveSnapshot: ignoring snapshot because it overflowed.\n");
    else
        StoreArchivedMessage(msg);
}

} // namespace qos
