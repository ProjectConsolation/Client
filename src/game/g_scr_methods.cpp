// The methods that any entity has.

#include "g_dvars.h"
#include "g_local.h"

#include "xanim/xanim_math.h"
#include "universal/snap_float.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace qos
{

using namespace anim_math;


static const float vec3_origin[3]{};
static constexpr float MAX_LOOP_FADE = 32.0f; // seconds

static const char *GetStringParam(uint32_t index)
{
    return SL_ConvertToString(Scr_GetConstString(index));
}

static const char *ClassName(const gentity_t *ent)
{
    return ent->classname ? SL_ConvertToString(ent->classname) : "";
}

static bool IsClass(const gentity_t *ent, const char *classname)
{
    return strcmp(ClassName(ent), classname) == 0;
}

static bool IsUseTrigger(const gentity_t *ent)
{
    return IsClass(ent, "trigger_use") || IsClass(ent, "trigger_use_touch");
}

static bool IsHintTrigger(const gentity_t *ent)
{
    return IsUseTrigger(ent) || IsClass(ent, "trigger_radius");
}

// ---- parts ----

static int32_t GetAttachmentParam(const gentity_t *ent)
{
    const int32_t index = Scr_GetInt(0);
    if (index < 0 || index >= MAX_ENTITY_ATTACHMENTS || !ent->attachModelNames[index])
        Scr_ParamError(0, "bad index");
    return index;
}

// jb_mp_s: 0x1019CE40
static void ScrCmd_GetAttachModelName(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    Scr_AddString(G_ModelName(ent->attachModelNames[GetAttachmentParam(ent)]));
}

// jb_mp_s: 0x1019CDA0
static void ScrCmd_GetAttachTagName(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    Scr_AddConstString(ent->attachTagNames[GetAttachmentParam(ent)]);
}

// jb_mp_s: 0x1019CCC0
static void ScrCmd_GetAttachIgnoreCollision(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    Scr_AddInt((int32_t)(ent->attachIgnoreCollision >> GetAttachmentParam(ent) & 1));
}

// jb_mp_s: 0x1019F940
static void ScrCmd_GetClanId(scr_entref_t)
{
    Scr_AddString("0");
}

// jb_mp_s: 0x1019F930
static void ScrCmd_GetClanName(scr_entref_t)
{
    Scr_AddString("");
}

static DObj_s *GetObjectOfEntity(const gentity_t *ent)
{
    DObj_s *const obj = G_GetEntDObj(ent);
    if (!obj)
        Scr_ObjectError("entity has no model");
    return obj;
}

// hidepart( part[, model] ). jb_mp_s: 0x101A0FD0, 0x101A0DF0
template <bool Hide>
static void ScrCmd_ShowPart(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    DObj_s *const obj = GetObjectOfEntity(ent);
    const scrString_t part = Scr_GetConstLowercaseString(0);
    uint8_t bone = 0xFE;
    if (Scr_GetNumParam() == 1)
    {
        if (!DObjGetBoneIndex(obj, part, &bone))
            Scr_Error(va("cannot find part '%s' in entity model", SL_ConvertToString(part)));
    }
    else
    {
        const char *const model = GetStringParam(1);
        if (!DObjGetModelBoneIndex(obj, model, part, &bone))
            Scr_Error(va("cannot find part '%s' in entity model '%s'", SL_ConvertToString(part), model));
    }
    const uint32_t bit = 0x80000000u >> (bone & 31);
    if (Hide)
        ent->s.partBits[bone >> 5] |= bit;
    else
        ent->s.partBits[bone >> 5] &= ~bit;
    DObjSetHidePartBits(obj, ent->s.partBits);
}

// jb_mp_s: 0x1019CBF0
static void ScrCmd_ShowAllParts(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    DObj_s *const obj = GetObjectOfEntity(ent);
    memset(ent->s.partBits, 0, sizeof(ent->s.partBits));
    DObjSetHidePartBits(obj, ent->s.partBits);
}

// ---- who sees or hears it ----

static void HideFromAll(gentity_t *ent)
{
    ent->r.clientMask[0] = -1;
    ent->r.clientMask[1] = -1;
}

static void ShowToClient(gentity_t *ent, int32_t clientNum)
{
    ent->r.clientMask[clientNum >> 5] &= ~(1 << (clientNum & 31));
}

static const gentity_t *GetPlayerParam(uint32_t index, const char *prefix)
{
    const gentity_t *const ent = Scr_GetEntity(index);
    if (!ent->client)
        Scr_ObjectError(va("%sentity %i is not a player", prefix, ent->s.number));
    return ent;
}

// jb_mp_s: 0x1019C260
static void ScrCmd_Hide(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    ent->s.lerp.eFlags |= 0x20;
    HideFromAll(ent);
}

// jb_mp_s: 0x1019C2B0
static void ScrCmd_Show(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    ent->s.lerp.eFlags &= ~0x20u;
    ent->r.clientMask[0] = 0;
    ent->r.clientMask[1] = 0;
}

// jb_mp_s: 0x1019C150
static void ScrCmd_ShowToPlayer(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    const gentity_t *const player = Scr_GetEntity(0);
    if (player->s.number >= com_playerSlots)
        Scr_ParamError(0, "showToClient error: param must be a client entity\n");
    ent->s.lerp.eFlags &= ~0x20u;
    ShowToClient(ent, player->s.number);
}

// jb_mp_s: 0x1019CAE0
static void ScrCmd_SetBroadcast(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    ent->r.svFlags = (uint8_t)((ent->r.svFlags & 0xF6) | SVF_BROADCAST);
}

// jb_mp_s: 0x1019CAA0
static void ScrCmd_SetNoBaseline(scr_entref_t entref)
{
    GetEntity(entref)->r.svFlags |= SVF_NOBASELINE;
}

// ---- sounds ----

// jb_mp_s: 0x101A7330
static gentity_t *ScrCmd_PlaySoundInternal(scr_entref_t entref, entity_event_t event)
{
    gentity_t *const ent = GetEntity(entref);
    const int32_t index = G_SoundAliasIndex(GetStringParam(0));
    gentity_t *const temp = G_TempEntity(ent->r.currentOrigin, event);
    temp->r.svFlags |= SVF_BROADCAST;
    temp->s.eventParm = index;
    return temp;
}

// jb_mp_s: 0x101A7E80
static void ScrCmd_PlaySound(scr_entref_t entref)
{
    ScrCmd_PlaySoundInternal(entref, EV_SOUND_ALIAS);
    if (Scr_GetNumParam() != 1)
        Scr_Error(va("playsound has %d parameters.  There should be exactly one.", Scr_GetNumParam()));
}

// jb_mp_s: 0x101A7270
static void ScrCmd_PlaySoundAsMaster(scr_entref_t entref)
{
    ScrCmd_PlaySoundInternal(entref, EV_SOUND_ALIAS_AS_MASTER);
    if (Scr_GetNumParam() != 1)
        Scr_Error(va("playsoundasmaster has %d parameters.  There should be exactly one.", Scr_GetNumParam()));
}

// jb_mp_s: 0x101A7D40
static void ScrCmd_PlaySoundToTeam(scr_entref_t entref)
{
    gentity_t *const temp = ScrCmd_PlaySoundInternal(entref, EV_SOUND_ALIAS);
    const char *const name = GetStringParam(1);
    const team_t team = G_TeamFromString(name);
    if ((int32_t)team < 0)
        Scr_Error(va("Illegal team string '%s'. Must be allies, or axis.", name));
    const gentity_t *const except = Scr_GetNumParam() >= 3 ? GetPlayerParam(2, "") : nullptr;
    HideFromAll(temp);
    for (int32_t i = 0; i < level.maxclients; ++i)
    {
        const gentity_t *const player = &g_entities[i];
        if (player->r.inuse && player != except && player->client && player->client->sess.cs.team == team)
            ShowToClient(temp, i);
    }
}

// jb_mp_s: 0x101A7CD0
static void ScrCmd_PlaySoundToPlayer(scr_entref_t entref)
{
    gentity_t *const temp = ScrCmd_PlaySoundInternal(entref, EV_SOUND_ALIAS);
    const gentity_t *const player = GetPlayerParam(1, "");
    HideFromAll(temp);
    ShowToClient(temp, player->s.number);
}

static float GetLoopFade(uint32_t index, const char *function) // seconds
{
    const float fade = Scr_GetFloat(index);
    if (fade < 0.0f || fade > MAX_LOOP_FADE)
        Scr_ParamError(index, va("%s: invalid fade value %f. it must be between 0 and 32 seconds.", function, fade));
    return fade;
}

// jb_mp_s: 0x101A7170
static void ScrCmd_PlayLoopSound(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    ent->s.loopSound.soundAlias = (uint16_t)G_SoundAliasIndex(GetStringParam(0));
    ent->r.broadcastTime = -1;
    ent->s.loopSound.fadeTime = Scr_GetNumParam() == 2 ? (uint16_t)(int32_t)(GetLoopFade(1, "playloopsound") * 1000.0f) : 0;
}

// jb_mp_s: 0x101A7000
static void ScrCmd_PlayLoopSoundToPlayer(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    ent->s.loopSound.soundAlias = (uint16_t)G_SoundAliasIndex(GetStringParam(0));
    ent->r.broadcastTime = -1;
    ent->s.loopSound.fadeTime = (uint16_t)(int32_t)(GetLoopFade(1, "playloopsoundtoplayer") * 1000.0);
    const gentity_t *const player = GetPlayerParam(2, "playloopsoundtoplayer: ");
    HideFromAll(ent);
    ShowToClient(ent, player->s.number);
}

// A negative time fades out; G_RunFrameForEntity counts it up to 0.
static void StopLoopSound(gentity_t *ent, int32_t fade)
{
    ent->r.broadcastTime = level.time + 300 + fade;
    ent->s.loopSound.fadeTime = (uint16_t)(int16_t)-fade;
}

// jb_mp_s: 0x1019C6F0
static void ScrCmd_StopLoopSound(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (Scr_GetNumParam())
    {
        StopLoopSound(ent, (int32_t)(GetLoopFade(0, "stoploopsound") * 1000.0f));
        return;
    }
    StopLoopSound(ent, 0);
    ent->s.loopSound.soundAlias = 0;
}

// jb_mp_s: 0x1019C560
static void ScrCmd_StopLoopSoundToPlayer(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (Scr_GetNumParam() != 2)
        Scr_Error("stoploopsoundtoplayer: requires 2 parameters, fadetime and player");
    StopLoopSound(ent, (int32_t)(GetLoopFade(0, "stoploopsoundtoplayer") * 1000.0f));
    const gentity_t *const player = GetPlayerParam(1, "stoploopsoundtoplayer: ");
    HideFromAll(ent);
    ShowToClient(ent, player->s.number);
}

// ---- models ----

static scrString_t GetTagParam(uint32_t index)
{
    if (Scr_GetNumParam() <= index)
        return 0;
    const scrString_t tag = Scr_GetConstLowercaseString(index);
    return SL_ConvertToString(tag)[0] ? tag : (scrString_t)0;
}

static const char *TagName(scrString_t tag)
{
    return tag ? SL_ConvertToString(tag) : "";
}

static bool IsAttached(const gentity_t *ent, const char *model, scrString_t tag)
{
    for (int32_t i = 0; i < MAX_ENTITY_ATTACHMENTS && ent->attachModelNames[i]; ++i)
    {
        if (ent->attachTagNames[i] == tag && _stricmp(G_ModelName(ent->attachModelNames[i]), model) == 0)
            return true;
    }
    return false;
}

// jb_mp_s: 0x101A80A0
static void ScrCmd_Attach(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    const char *const model = GetStringParam(0);
    const scrString_t tag = GetTagParam(1);
    const bool ignoreCollision = Scr_GetNumParam() > 2 && Scr_GetInt(2);
    if (IsAttached(ent, model, tag))
        Scr_Error(va("model '%s' already attached to tag '%s'", model, TagName(tag)));
    if (!G_EntAttach(ent, model, tag, ignoreCollision))
        Scr_Error(va("failed to attach model '%s' to tag '%s'", model, TagName(tag)));
}

// jb_mp_s: 0x101A7F20
static void ScrCmd_Detach(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    const char *const model = GetStringParam(0);
    const scrString_t tag = GetTagParam(1);
    if (G_EntDetach(ent, model, tag))
        return;
    gi.print(23, "Current attachments:\n");
    for (int32_t i = 0; i < MAX_ENTITY_ATTACHMENTS && ent->attachModelNames[i]; ++i)
        gi.print(23, va("model: '%s', tag: '%s'\n", G_ModelName(ent->attachModelNames[i]),
                          TagName(ent->attachTagNames[i])));
    Scr_Error(va("failed to detach model '%s' from tag '%s'", model, TagName(tag)));
}

// jb_mp_s: 0x101A7EE0
static void ScrCmd_DetachAll(scr_entref_t entref)
{
    G_EntDetachAll(GetEntity(entref));
}

static void ScrCmd_GetAttachSize(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    int32_t count = 0;
    while (count < MAX_ENTITY_ATTACHMENTS && ent->attachModelNames[count])
        ++count;
    Scr_AddInt(count);
}

// jb_mp_s: 0x101A7C00
static void ScrCmd_SetModel(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    G_SetModel(ent, GetStringParam(0));
    for (uint32_t i = 1; i < Scr_GetNumParam(); ++i)
        G_EntAttach(ent, GetStringParam(i), 0, false);
    G_DObjUpdate(ent);
    SV_LinkEntity(ent);
}

// jb_mp_s: 0x101A1F20
static void ScrCmd_LinkTo(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (Scr_GetType(0) != SCR_VAR_POINTER || Scr_GetPointerType(0) != SCR_VAR_ENTITY)
        Scr_ParamError(0, "not an entity");
    if (!(ent->flags & FL_SUPPORTS_LINKTO))
        Scr_ObjectError(va("entity (classname: '%s') does not currently support linkTo", ClassName(ent)));
    gentity_t *const parent = Scr_GetEntity(0);
    const uint32_t count = Scr_GetNumParam();
    const scrString_t tag = GetTagParam(1);
    bool linked;
    if (count > 2)
    {
        float originOffset[3];
        float anglesOffset[3];
        Scr_GetVector(2, originOffset);
        Scr_GetVector(3, anglesOffset);
        linked = G_EntLinkToWithOffset(ent, parent, tag, originOffset, anglesOffset);
    }
    else
    {
        linked = G_EntLinkTo(ent, parent, tag);
    }
    if (linked)
        return;

    if (!G_GetEntDObj(parent))
    {
        if (!parent->model)
            Scr_Error("failed to link entity since parent has no model");
        Scr_Error(va("failed to link entity since parent model '%s' is invalid", G_ModelName(parent->model)));
    }
    if (tag && G_GetBoneIndex(parent, tag) < 0)
        Scr_Error(va("failed to link entity since tag '%s' does not exist in parent model '%s'", TagName(tag),
            G_ModelName(parent->model)));
    Scr_Error("failed to link entity");
}

// jb_mp_s: 0x1019D860
static void ScrCmd_Unlink(scr_entref_t entref)
{
    G_EntUnlink(GetEntity(entref));
}

// jb_mp_s: 0x1019CB30
static void ScrCmd_EnableLinkTo(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (ent->flags & FL_SUPPORTS_LINKTO)
        Scr_ObjectError("entity already has linkTo enabled");
    if (ent->s.eType != ET_GENERAL || ent->physicsObject)
        Scr_ObjectError(va("entity (classname: '%s') does not currently support enableLinkTo", ClassName(ent)));
    ent->flags |= FL_SUPPORTS_LINKTO;
}

static void GetTagMatrixParam(const gentity_t *ent, float tagMat[4][3])
{
    const scrString_t tag = Scr_GetConstLowercaseString(0);
    if (!G_GetEntDObj(ent))
        Scr_ObjectError(va("entity has no model defined (classname '%s')", ClassName(ent)));
    if (!G_DObjGetWorldTagMatrix(ent, tag, tagMat))
        Scr_ParamError(0, va("tag '%s' does not exist in model '%s' (or any attached submodels)", TagName(tag),
                              G_ModelName(ent->model)));
}

// SUQOS: the DLL keeps the last matrix in level.cachedTagMat; the result is the same.
// jb_mp_s: 0x101A23C0
static void GScr_GetTagOrigin(scr_entref_t entref)
{
    float tagMat[4][3];
    GetTagMatrixParam(GetEntity(entref), tagMat);
    Scr_AddVector(tagMat[3]);
}

// jb_mp_s: 0x101A2360
static void GScr_GetTagAngles(scr_entref_t entref)
{
    float tagMat[4][3];
    float angles[3];
    GetTagMatrixParam(GetEntity(entref), tagMat);
    G_AxisToAngles(tagMat, angles);
    Scr_AddVector(angles);
}

// ---- place ----

// jb_mp_s: 0x1019F670
static void ScrCmd_GetOrigin(scr_entref_t entref)
{
    Scr_AddVector(GetEntity(entref)->r.currentOrigin);
}

// jb_mp_s: 0x1019F5F0
static void ScrCmd_GetPlayerVelocity(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    Scr_AddVector(ent->client ? ent->client->ps.velocity : vec3_origin);
}

// jb_mp_s: 0x1019F570
static void ScrCmd_GetEye(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    const float eye[3] = { ent->r.currentOrigin[0], ent->r.currentOrigin[1], ent->r.currentOrigin[2] + 40.0f };
    Scr_AddVector(eye);
}

static void GScr_LocalToWorldCoords(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    float local[3];
    float world[3];
    float axis[3][3];
    Scr_GetVector(0, local);
    AnglesToAxis(ent->r.currentAngles, axis);
    MatrixTransformVector(local, axis, world);
    Vec3Add(world, ent->r.currentOrigin, world);
    Scr_AddVector(world);
}

static void GScr_WorldToLocalCoords(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    float world[3];
    float local[3];
    float axis[3][3];
    Scr_GetVector(0, world);
    Vec3Sub(world, ent->r.currentOrigin, world);
    AnglesToAxis(ent->r.currentAngles, axis);
    MatrixTransposeTransformVector(world, axis, local);
    Scr_AddVector(local);
}

// jb_mp_s: 0x1019C830
static void ScrCmd_IsTouching(scr_entref_t entref)
{
    const auto isExact = [](const gentity_t *ent) {
        return ent->r.bmodel || (ent->r.svFlags & (SVF_TRIGGER_CYLINDER | SVF_TRIGGER_DISK));
    };
    const gentity_t *box = GetEntity(entref);
    const gentity_t *shape = Scr_GetEntity(0);
    if (isExact(box))
    {
        if (isExact(shape))
            Scr_ObjectError("istouching cannot be called on 2 brush/cylinder entities");
        const gentity_t *const other = shape;
        shape = box;
        box = other;
    }
    float mins[3];
    float maxs[3];
    Vec3Add(box->r.currentOrigin, box->r.mins, mins);
    Vec3Add(box->r.currentOrigin, box->r.maxs, maxs);
    // A box that is wider than high is made higher: it would not be a capsule.
    const float width = std::fmax(maxs[0] - mins[0], maxs[1] - mins[1]);
    const float height = maxs[2] - mins[2];
    if (width > height)
    {
        mins[2] -= (width - height) * 0.5f;
        maxs[2] += (width - height) * 0.5f;
    }
    Scr_AddInt(SV_EntityContact(mins, maxs, shape));
}

// jb_mp_s: 0x1019B680
static void GScr_PlaceSpawnPoint(scr_entref_t entref)
{
    static constexpr float playerMins[3] = { -15.0f, -15.0f, 0.0f };
    static constexpr float playerMaxs[3] = { 15.0f, 15.0f, 70.0f };
    gentity_t *const ent = GetEntity(entref);
    float start[3];
    float end[3];
    trace_t trace;
    Vec3Copy(ent->r.currentOrigin, start);
    Vec3Copy(start, end);
    end[2] += 128.0f;
    G_TraceCapsule(&trace, start, playerMins, playerMaxs, end, ent->s.number, MASK_PLAYERSOLID);
    start[2] += (end[2] - start[2]) * trace.fraction;
    end[2] = start[2] - 262144.0f;
    G_TraceCapsule(&trace, start, playerMins, playerMaxs, end, ent->s.number, MASK_PLAYERSOLID);
    ent->s.groundEntityNum = Trace_GetEntityHitId(&trace);
    start[2] += (end[2] - start[2]) * trace.fraction;
    G_TraceCapsule(&trace, start, playerMins, playerMaxs, start, ent->s.number, MASK_PLAYERSOLID);
    if (trace.allsolid)
        gi.printWarning(23, va("WARNING: Spawn point entity %i is in solid at (%i, %i, %i)\n", ent->s.number,
                                 (int32_t)ent->r.currentOrigin[0], (int32_t)ent->r.currentOrigin[1],
                                 (int32_t)ent->r.currentOrigin[2]));
    G_SetOrigin(ent, start);
}

static void GScr_ConeTrace(scr_entref_t entref, uint32_t contentMask)
{
    gentity_t *const ent = GetEntity(entref);
    float origin[3];
    Scr_GetVector(0, origin);
    // The entity in the second parameter is left out of the traces.
    gentity_t *const ignore = Scr_GetNumParam() > 1 ? Scr_GetEntity(1) : nullptr;
    const int32_t oldContents = ignore ? (int32_t)ignore->r.contents : 0;
    if (ignore)
        ignore->r.contents = 0;
    const float seen = CanDamage(ent, origin, (int32_t)contentMask);
    if (ignore)
        ignore->r.contents = (uint32_t)oldContents;
    Scr_AddFloat(seen);
}

// jb_mp_s: 0x101A24F0
static void GScr_DamageConeTrace(scr_entref_t entref)
{
    GScr_ConeTrace(entref, 0x802891);
}

// jb_mp_s: 0x101A24D0
static void GScr_SightConeTrace(scr_entref_t entref)
{
    GScr_ConeTrace(entref, 0x801);
}

// ---- state ----

// jb_mp_s: 0x101A1880
static void ScrCmd_Delete(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (ent->client)
        Scr_ObjectError("Cannot delete a client entity");
    if (level.currentEntityThink == ent->s.number)
        Scr_ObjectError("Cannot delete entity during its think");
    Scr_Notify(ent, SL_FindString("death"), 0);
    G_FreeEntity(ent);
}

// jb_mp_s: 0x1019C0C0
static void ScrCmd_SetContents(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    const int32_t contents = Scr_GetInt(0);
    Scr_AddInt((int32_t)ent->r.contents);
    ent->r.contents = (uint32_t)contents;
    SV_LinkEntity(ent);
}

// jb_mp_s: 0x1019C400
static void ScrCmd_GetNormalHealth(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    if (ent->client)
        Scr_AddFloat(ent->health ? (float)ent->health / (float)ent->client->sess.maxHealth : 0.0f);
    else
        Scr_AddFloat((float)ent->health); // not a part of its maximum
}

// jb_mp_s: 0x1019C2F0
static void ScrCmd_SetNormalHealth(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    const float fraction = std::fmin(Scr_GetFloat(0), 1.0f);
    int32_t health;
    if (ent->client)
    {
        health = SnapFloatToInt((float)ent->client->sess.maxHealth * fraction);
        gi.sendServerCommand(ent->s.number, G_CMD_CAN_IGNORE, va("%c \"%i\"", 'I', 0));
    }
    else
    {
        health = ent->maxHealth ? (int32_t)((double)ent->maxHealth * fraction) : (int32_t)fraction;
    }
    if (health <= 0)
    {
        G_Printf("ERROR: Cannot setnormalhealth to 0 or below.\n");
        return;
    }
    ent->health = health;
}

// jb_mp_s: 0x1019C4D0
static void ScrCmd_SetBlinkRate(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (ent->s.eType != ET_MISSILE)
        Scr_ObjectError("SetBlinkRate is only valid on missile entities");
    ent->s.lerp.u.missile.blinkStart = level.time;
    ent->s.lerp.u.missile.blinkRate = Scr_GetInt(0);
    if (!ent->s.lerp.u.missile.blinkRate)
        ent->s.lerp.u.missile.blinkStart = 0;
}

// jb_mp_s: 0x1019BEF0
static void GScr_GetEntityNumber(scr_entref_t entref)
{
    Scr_AddInt(GetEntity(entref)->s.number);
}

// jb_mp_s: 0x1019BE70 and 0x1019BDF0
template <bool Enable>
static void GScr_GrenadeTouchDamage(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (!IsClass(ent, "trigger_damage"))
        Scr_ObjectError("Currently on supported on damage triggers");
    if (Enable)
        ent->flags |= FL_GRENADE_TOUCH_DAMAGE;
    else
        ent->flags &= ~(uint32_t)FL_GRENADE_TOUCH_DAMAGE;
}

// jb_mp_s: 0x1019BC60 and 0x1019BBE0
template <bool Enable>
static void GScr_AimAssist(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (!ent->r.bmodel)
        Scr_ObjectError("Currently only supported on entities with brush models");
    if (Enable)
        ent->s.lerp.eFlags |= 0x800;
    else
        ent->s.lerp.eFlags &= ~0x800u;
}

// clip, stock, weapon name. jb_mp_s: 0x101A0800
static void ScrCmd_ItemWeaponSetAmmo(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (ent->s.eType != ET_ITEM)
        Scr_ObjectError("Entity is not an item.");
    if (ent->s.index <= 0)
        Scr_ObjectError("Item entity is not a weapon.");
    int32_t clip = Scr_GetInt(0);
    if (clip < 0)
        Scr_ParamError(0, "Ammo count must not be negative");
    const int32_t stock = Scr_GetInt(1);
    if (stock < 0)
        Scr_ParamError(1, "Ammo count must not be negative");
    // Without a weapon that is known, nothing is stored.
    const int32_t weapon = Scr_GetNumParam() > 2 ? G_GetWeaponIndexForName(GetStringParam(2)) : 0;
    if (weapon <= 0)
        return;
    clip = std::min(clip, gi.getWeaponDef(weapon)->iClipSize);
    ent->item[0].ammoCount = stock;
    ent->item[0].clipAmmoCount = clip;
}

// jb_mp_s: 0x101A7430
static void GScr_GetAmmoCount(scr_entref_t entref)
{
    const gentity_t *const ent = GetPlayerEntity(entref);
    const int32_t weapon = G_GetWeaponIndexForName(GetStringParam(0));
    if (!weapon)
    {
        Scr_AddInt(0);
        return;
    }
    const WeaponDef *const weapDef = gi.getWeaponDef(weapon);
    const playerState_t &ps = ent->client->ps;
    Scr_AddInt(ps.ammoclip[weapDef->iClipIndex] + ps.ammo[weapDef->iAmmoIndex]);
}

// ---- triggers and hints ----

// jb_mp_s: 0x1019BF60
static void GScr_UseTriggerRequireLookAt(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (!IsClass(ent, "trigger_use") && !(ent->r.contents & CONTENTS_TRIGGER_USE))
        Scr_Error("The UseTriggerRequireLookAt command only works on trigger_use entities.\n");
    ent->trigger.requireLookAt = !Scr_GetNumParam() || Scr_GetInt(0);
}

// jb_mp_s: 0x1019AA70
static void GScr_SetUseable(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    const uint32_t oldContents = ent->r.contents;
    if (Scr_GetNumParam() && !Scr_GetInt(0))
    {
        ent->r.contents &= ~(uint32_t)CONTENTS_TRIGGER_USE;
    }
    else
    {
        ent->r.contents |= CONTENTS_TRIGGER_USE;
        if (!ent->s.un2.anonymous)
            ent->s.un2.anonymous = 2; // HINT_ACTIVATE
    }
    if (ent->r.contents != oldContents)
    {
        SV_UnlinkEntity(ent);
        SV_LinkEntity(ent);
    }
}

extern const char *const g_hintStrings[];

// jb_mp_s: 0x101A0BF0
static void GScr_SetCursorHint(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    const char *const name = GetStringParam(0);
    const bool canInherit = IsHintTrigger(ent);
    if (canInherit && _stricmp(name, "HINT_INHERIT") == 0)
    {
        ent->s.un2.anonymous = -1;
        return;
    }
    if (const int32_t hint = G_GetHintIndex(name))
    {
        ent->s.un2.anonymous = hint;
        return;
    }
    gi.print(23, "List of valid hint type strings\n");
    if (canInherit)
        gi.print(23, "HINT_INHERIT (for trigger_use, trigger_use_touch, or trigger_radius entities only)\n");
    for (int32_t i = 1; g_hintStrings[i]; ++i)
        gi.print(23, va("%s\n", g_hintStrings[i]));
    Scr_Error(va("%s is not a valid hint type. See above for list of valid hint types\n", name));
}

// jb_mp_s: 0x101A6E90
static void GScr_SetHintString(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (!IsHintTrigger(ent) && !(ent->r.contents & CONTENTS_TRIGGER_USE))
        Scr_Error("The setHintString command only works on trigger_use, trigger_use_touch, or trigger_radius "
                  "entities.\n");
    if (Scr_GetType(0) == SCR_VAR_STRING && !Scr_GetString(0)[0])
    {
        ent->s.un1.eventParm2 = 255;
        return;
    }
    char message[1024];
    Scr_ConstructMessageString(0, (int32_t)Scr_GetNumParam() - 1, "Hint String", message, sizeof(message));
    const int32_t index = G_GetHintStringIndex(message);
    if (index < 0)
        Scr_Error(va("Too many different hintstring values. Max allowed is %i different strings",
            CS_HINT_STRINGS_COUNT));
    ent->s.un1.eventParm2 = index;
}

// jb_mp_s: 0x1019DB30
static void GScr_SetTeamForTrigger(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (!IsHintTrigger(ent))
        Scr_Error(va("setteamfortrigger: trigger entity must be of type %s or %s", "trigger_use",
            "trigger_use_touch"));
    const char *const name = GetStringParam(0);
    const team_t team = strcmp(name, "none") == 0 ? TEAM_FREE : G_TeamFromString(name);
    if ((int32_t)team < 0)
        Scr_Error(va("setteamfortrigger: invalid team used must be %s, %s or %s", "allies", "axis", "none"));
    ent->team = (uint8_t)team;
}

static gentity_t *GetClaimTrigger(const char *function)
{
    gentity_t *const trigger = Scr_GetEntity(0);
    if (!IsUseTrigger(trigger))
        Scr_Error(va("%s: trigger entity must be of type %s or %s", function, "trigger_use", "trigger_use_touch"));
    return trigger;
}

// jb_mp_s: 0x1019B030
static void GScr_ClientClaimTrigger(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    if (!ent->client)
        Scr_Error("clientclaimtrigger: claimer must be a client.");
    gentity_t *const trigger = GetClaimTrigger("clientclaimtrigger");
    if (trigger->trigger.singleUserEntIndex == ENTITYNUM_NONE)
        trigger->trigger.singleUserEntIndex = ent->client->ps.clientNum;
}

// jb_mp_s: 0x1019AF30
static void GScr_ClientReleaseTrigger(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    if (!ent->client)
        Scr_Error("clientreleasetrigger: releaser must be a client.");
    gentity_t *const trigger = GetClaimTrigger("clientreleasetrigger");
    if (trigger->trigger.singleUserEntIndex == ent->client->ps.clientNum)
        trigger->trigger.singleUserEntIndex = ENTITYNUM_NONE;
}

// jb_mp_s: 0x1019AE90
static void GScr_ReleaseClaimedTrigger(scr_entref_t entref)
{
    gentity_t *const trigger = GetEntity(entref);
    if (!IsUseTrigger(trigger))
        Scr_Error(va("releaseclaimedtrigger: trigger entity must be of type %s or %s", "trigger_use",
            "trigger_use_touch"));
    trigger->trigger.singleUserEntIndex = ENTITYNUM_NONE;
}

// ---- players ----

// jb_mp_s: 0x101A2D00
static void GScr_ShellShock(scr_entref_t entref)
{
    gentity_t *const ent = GetPlayerEntity(entref);
    if (Scr_GetNumParam() != 2)
        Scr_Error("USAGE: <player> shellshock(<shellshockname>, <duration>)\n");
    const char *const name = GetStringParam(0);
    int32_t index = 1;
    while (index < CS_SHELLSHOCKS_COUNT && _stricmp(gi.getConfigstring(CS_SHELLSHOCKS + index), name) != 0)
        ++index;
    if (index == CS_SHELLSHOCKS_COUNT)
        Scr_Error(va("shellshock '%s' was not precached\n", name));
    const int32_t duration = SnapFloatToInt(Scr_GetFloat(1) * 1000.0f);
    if (duration < 0 || duration > 60000)
        Scr_ParamError(1, va("duration %g should be >= 0 and <= 60", (float)duration * 0.001f));
    playerState_t &ps = ent->client->ps;
    ps.shellshockIndex = index;
    ps.shellshockTime = level.time;
    ps.shellshockDuration = duration;
    if (ent->health > 0)
        ps.pm_flags |= PMF_SHELLSHOCKED;
}

// jb_mp_s: 0x1019D5E0
static void GScr_StopShellShock(scr_entref_t entref)
{
    playerState_t &ps = GetPlayerEntity(entref)->client->ps;
    if (Scr_GetNumParam())
        Scr_Error("USAGE: <player> stopshellshock()\n");
    ps.shellshockIndex = 0;
    ps.shellshockTime = 0;
    ps.shellshockDuration = 0;
    ps.pm_flags &= ~(uint32_t)PMF_SHELLSHOCKED;
}

static constexpr int32_t STAT_BYTE_COUNT = 2000;
static constexpr int32_t STAT_COUNT = 3500;

// jb_mp_s: 0x1019B290
static void GScr_GetStat(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    if (!ent->client)
        Scr_ObjectError("getstat: entity must be a player entity");
    const int32_t index = Scr_GetInt(0);
    if (index < 0 || index >= STAT_COUNT)
        Scr_Error(va("getstat: invalid index %i", index));
    Scr_AddInt(index < STAT_COUNT - 2 ? gi.getStat(ent->s.number, index) : 0);
}

// jb_mp_s: 0x1019B140
static void GScr_SetStat(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    if (!ent->client)
        Scr_ObjectError("setstat: entity must be a player entity");
    if (Scr_GetNumParam() != 2)
        Scr_Error(va("setstat: takes 2 arguments, got %i.\n", Scr_GetNumParam()));
    const int32_t index = Scr_GetInt(0);
    const int32_t value = Scr_GetInt(1);
    if (index < 0 || index >= STAT_COUNT)
        Scr_Error(va("setstat: invalid index %i", index));
    if (index < STAT_BYTE_COUNT && (value < 0 || value > 255))
        Scr_Error(va("setstat: index %i is a byte value, and you're trying to set it to %i", index, value));
    gi.setStat(ent->s.number, index, value);
}

static void GScr_SendLeaderboards(scr_entref_t entref)
{
    gi.sendServerCommand(GetEntity(entref)->s.number, G_CMD_RELIABLE, va("%c", 'O'));
}

// jb_mp_s: 0x1019B600
static void GScr_UpdateScores(scr_entref_t entref)
{
    const int32_t clientNum = GetEntity(entref)->s.number;
    gi.sendServerCommand(clientNum, G_CMD_CAN_IGNORE, va("%c %i", 'H', level.teamScores[TEAM_ALLIES]));
    gi.sendServerCommand(clientNum, G_CMD_CAN_IGNORE, va("%c %i", 'G', level.teamScores[TEAM_AXIS]));
}

// jb_mp_s: 0x1019D7E0
static void ScrCmd_SetMoveSpeedScale(scr_entref_t entref)
{
    GetPlayerEntity(entref)->client->sess.moveSpeedScaleMultiplier = Scr_GetFloat(0);
}

// jb_mp_s: 0x1019D6D0
static void ScrCmd_IsBlindAiming(scr_entref_t entref)
{
    const uint32_t flags = GetPlayerEntity(entref)->client->ps.coverState.flags;
    Scr_AddInt((flags & COVER_IN_COVER) ? flags >> 28 & 1 : 0);
}

// jb_mp_s: 0x1019D670
static void ScrCmd_IsInCover(scr_entref_t entref)
{
    Scr_AddInt(GetPlayerEntity(entref)->client->ps.coverState.flags & COVER_IN_COVER);
}

// Bits of the perks, as in PlayerCmd_SetPerk.
template <int32_t Perk>
static void ScrCmd_HasPerkNumber(scr_entref_t entref)
{
    Scr_AddInt(GetPlayerEntity(entref)->client->ps.perks >> Perk & 1);
}

// ---- damage ----

// jb_mp_s: 0x101A87E0
static void GScr_EntityRadiusDamage(scr_entref_t entref)
{
    Scr_RadiusDamageInternal(GetEntity(entref));
}

// jb_mp_s: 0x101A8300
static void GScr_Detonate(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if (ent->s.eType != ET_MISSILE || gi.getWeaponDef(ent->s.weapon)->weapType != WEAPTYPE_GRENADE)
        Scr_Error("entity is not a grenade");
    if (Scr_GetNumParam())
    {
        if (Scr_GetType(0) == SCR_VAR_UNDEFINED)
        {
            ent->parent = G_WorldEntity();
        }
        else
        {
            gentity_t *const owner = Scr_GetEntity(0);
            if (!owner->client)
                Scr_ParamError(0, "Entity is not a player");
            ent->parent = owner;
        }
    }
    G_ExplodeMissile(ent);
}

// startragdoll( [directly, [origin, inner radius, outer radius, force]] ). jb_mp_s: 0x1019AB70
static void GScr_StartRagdoll(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    const uint32_t count = Scr_GetNumParam();
    const int32_t directly = count ? Scr_GetInt(0) : 0;
    if (!ragdoll_enable.current.enabled)
        return;
    trajectory_t &pos = ent->s.lerp.pos;
    trajectory_t &apos = ent->s.lerp.apos;
    pos.trType = TR_RAGDOLL;
    apos.trType = TR_RAGDOLL;
    Vec3Copy(ent->r.currentOrigin, pos.trBase);
    Vec3Clear(pos.trDelta);
    pos.trDuration = directly;
    Vec3Copy(ent->r.currentAngles, apos.trBase);
    Vec3Clear(apos.trDelta);
    apos.trDuration = 0;
    if (count <= 1)
        return;

    // The start of an explosion goes with it to the clients.
    float origin[3];
    Scr_GetVector(1, origin);
    apos.trDuration = 1;
    Vec3Copy(origin, apos.trBase);
    const float innerRadius = count > 2 ? Scr_GetFloat(2) : 3.4028235e38f;
    const float outerRadius = count > 3 ? Scr_GetFloat(3) : innerRadius;
    float force = count > 4 ? Scr_GetFloat(4) : 1.0f;
    float dir[3];
    Vec3Sub(ent->r.currentOrigin, origin, dir);
    dir[2] += 36.0f;
    const float distance = std::sqrt(Vec3Dot(dir, dir));
    if (distance >= outerRadius)
        return;
    if (distance > innerRadius)
        force *= (outerRadius - distance) / (outerRadius - innerRadius);
    const auto normalize = [](float *v) {
        const float length = std::sqrt(Vec3Dot(v, v));
        if (length > 0.0f)
            Vec3Scale(v, 1.0f / length, v);
    };
    normalize(dir);
    dir[2] += ragdoll_explode_upbias.current.value;
    normalize(dir);
    Vec3Scale(dir, ragdoll_explode_force.current.value * force, apos.trDelta);
}

static void GScr_IsRagdoll(scr_entref_t entref)
{
    Scr_AddInt(GetEntity(entref)->s.lerp.pos.trType == TR_RAGDOLL);
}

// ---- entities ----

// jb_mp_s: 0x101A1950
static void ScrCmd_UseBy(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    gentity_t *const user = Scr_GetEntity(0);
    Scr_AddEntity(user);
    Scr_Notify(ent, SL_FindString("trigger"), 1);
    if (const auto use = entityHandlers[ent->handler].use)
        use(ent, user, user);
}

// jb_mp_s: 0x1019C030
static void Scr_SetStableMissile(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    const int32_t stable = Scr_GetInt(0);
    if (ent->s.eType != ET_PLAYER)
        Scr_Error("Type should be a player");
    if (stable)
        ent->flags |= FL_STABLE_MISSILES;
    else
        ent->flags &= ~(uint32_t)FL_STABLE_MISSILES;
}

// No hints for the use button for so many ms. jb_mp_s: 0x1019C7E0
static void ScrCmd_NoActivateMsgTime(scr_entref_t entref)
{
    const gentity_t *const ent = GetEntity(entref);
    const int32_t time = Scr_GetInt(0);
    if (!ent->client) // SUQOS: DEVIATION - the DLL writes to address 0 + 13500.
        Scr_ObjectError("not a player entity");
    ent->client->noActivateMsgTime = level.time + time;
}

// jb_mp_s: 0x1019C220, 0x1019C1E0
template <bool On>
static void ScrCmd_Laser(scr_entref_t entref)
{
    constexpr uint32_t EF_LASER = 0x4000;
    gentity_t *const ent = GetEntity(entref);
    if constexpr (On)
        ent->s.lerp.eFlags |= EF_LASER;
    else
        ent->s.lerp.eFlags &= ~EF_LASER;
}

// Only single player has a use for this byte and for the two names below: of a player it is part of fTorsoPitch.
// jb_mp_s: 0x1019BFE0
static void ScrCmd_SetBondAwareness(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    ((uint8_t *)&ent->s.un3.anonymous.data[2])[1] = Scr_GetInt(0) != 0;
}

static void AddStringOrNothing(uint16_t string)
{
    Scr_AddString(string ? SL_ConvertToString(string) : "");
}

// jb_mp_s: 0x1019D980
static void ScrCmd_GetTargetAnim(scr_entref_t entref)
{
    AddStringOrNothing((uint16_t)((uint32_t)GetEntity(entref)->s.un3.anonymous.data[3] >> 16));
}

// jb_mp_s: 0x1019D910
static void ScrCmd_GetSelfAnim(scr_entref_t entref)
{
    AddStringOrNothing((uint16_t)GetEntity(entref)->s.un3.anonymous.data[3]);
}

// jb_mp_s: 0x1019A9B0
static void GScr_GetCorpseAnim(scr_entref_t entref)
{
    constexpr uint32_t ANIM_TOGGLEBIT = 0x200;
    const gentity_t *const ent = GetEntity(entref);
    if (ent->s.eType != ET_PLAYER_CORPSE)
        Scr_Error("Only valid on player corpses");
    Scr_AddAnim(G_GetCorpseAnims(G_GetPlayerCorpseIndex(ent)), ent->s.un3.player.legsAnim & ~ANIM_TOGGLEBIT);
}

// jb_mp_s: 0x1019BDB0, 0x1019BD70
template <bool Bounces>
static void ScrCmd_GrenadeBounce(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    if constexpr (Bounces)
        ent->flags &= ~(uint32_t)FL_GLASS;
    else
        ent->flags |= FL_GLASS;
}

// jb_mp_s: 0x1019BCE0
static void GScr_MissileSetTarget(scr_entref_t entref)
{
    gentity_t *const ent = GetEntity(entref);
    gentity_t *const target = Scr_GetEntity(0);
    if (!IsClass(ent, "rocket"))
        Scr_Error(va("Entity %i is not a rocket\n", ent->s.number));
    ent->missile.target = target;
}

// setrightarc and the other three. jb_mp_s: 0x1019BB40, 0x1019BAB0, 0x1019BA10, 0x1019B980
template <bool Maximum, int32_t Axis>
static void GScr_SetArc(scr_entref_t entref)
{
    turretInfo_t *const turret = GetEntity(entref)->pTurretInfo;
    if (!turret)
        Scr_Error("entity is not a turret");
    const float angle = Scr_GetFloat(0);
    if constexpr (Maximum)
        turret->arcmax[Axis] = angle < 0.0f ? 0.0f : angle;
    else
        turret->arcmin[Axis] = -angle > 0.0f ? 0.0f : -angle;
}

// ---- players ----

// jb_mp_s: 0x1019D0E0
static void GScr_ViewKick(scr_entref_t entref)
{
    const gentity_t *const ent = GetPlayerEntity(entref);
    if (Scr_GetNumParam() != 2)
        Scr_Error("USAGE: <player> viewkick <force 0-127> <source position>\n");
    gclient_t *const client = ent->client;
    client->damage_blood = (Scr_GetInt(0) * ent->maxHealth + 50) / 100;
    if (client->damage_blood < 0)
        Scr_Error(va("viewkick: damage %g < 0\n", Scr_GetFloat(0)));
    float source[3];
    Scr_GetVector(1, source);
    Vec3Sub(client->ps.origin, source, client->damage_from);
}

// setdepthoffield( near start, near end, far start, far end, near blur, far blur ). jb_mp_s: 0x1019D250
static void GScr_SetDepthOfField(scr_entref_t entref)
{
    const gentity_t *const ent = GetPlayerEntity(entref);
    if (Scr_GetNumParam() != 6)
        Scr_Error("Incorrect number of parameters\n");
    float nearStart = Scr_GetFloat(0);
    float nearEnd = Scr_GetFloat(1);
    float farStart = Scr_GetFloat(2);
    float farEnd = Scr_GetFloat(3);
    const float nearBlur = Scr_GetFloat(4);
    const float farBlur = Scr_GetFloat(5);
    if (nearStart < 0.0f)
        Scr_ParamError(0, "near start must be >= 0");
    if (nearEnd < 0.0f)
        Scr_ParamError(1, "near end must be >= 0");
    if (farStart < 0.0f)
        Scr_ParamError(2, "far start must be >= 0");
    if (farEnd < 0.0f)
        Scr_ParamError(3, "far end must be >= 0");
    if (nearBlur < 4.0f || nearBlur > 100.0f)
        Scr_ParamError(4, va("near blur should be between %g and %g", 4.0, 100.0));
    if (farBlur < 0.0f || farBlur > nearBlur)
        Scr_ParamError(5, va("far blur should be >= %g and <= near blur", 0.0));
    if (nearStart >= nearEnd)
    {
        nearStart = 0.0f;
        nearEnd = 0.0f;
    }
    if (farStart >= farEnd || farBlur == 0.0f)
    {
        farStart = 0.0f;
        farEnd = 0.0f;
    }
    else if (nearEnd > farStart)
    {
        Scr_ParamError(2, "far start must be >= near end, or far depth of field should be disabled with far start >= "
                          "far end or far blur == 0");
    }
    playerState_t &ps = ent->client->ps;
    ps.dofNearStart = nearStart;
    ps.dofNearEnd = nearEnd;
    ps.dofFarStart = farStart;
    ps.dofFarEnd = farEnd;
    ps.dofNearBlur = nearBlur;
    ps.dofFarBlur = farBlur;
}

// jb_mp_s: 0x1019B460
static void ScrCmd_SetLbStatMapping(scr_entref_t entref)
{
    constexpr uint32_t MAX_LEADERBOARDS = 29;
    constexpr uint32_t MAX_STATS_MAPPED = 3499;
    const gentity_t *const ent = GetEntity(entref);
    if (!ent->client)
        Scr_Error("setLbStatMapping Error: entity must be a player entity");
    if (Scr_GetNumParam() != 2)
        Scr_ParamError(0, "setLbStatMapping [lb_index] [stat_index]");
    const uint32_t leaderboard = (uint32_t)Scr_GetInt(0);
    const uint32_t stat = (uint32_t)Scr_GetInt(1);
    if (leaderboard >= MAX_LEADERBOARDS)
        Scr_ParamError(0, va("setLbStatMapping Error: param 1 must be between 0 and %i", (int32_t)MAX_LEADERBOARDS));
    if (stat >= MAX_STATS_MAPPED)
        Scr_ParamError(1, va("setLbStatMapping Error: param 2 must be between 0 and %i", (int32_t)MAX_STATS_MAPPED));
    gi.sendServerCommand(ent->s.number, G_CMD_RELIABLE, va("%c %i %i", 'P', (int32_t)leaderboard, (int32_t)stat));
}

// playeranimscriptevent( animation[, entity] ). The DLL looks for the entity in the first parameter, which has the
// name, so the second form always fails. jb_mp_s: 0x1019F6E0
static void ScrCmd_PlayerAnimScriptEvent(scr_entref_t entref)
{
    CustomAnimState &state = GetPlayerEntity(entref)->client->ps.customAnimState;
    state.flags |= 1;
    state.customAnim = Scr_GetConstString(0);
    if (Scr_GetNumParam() != 2)
    {
        state.originEntity = ENTITYNUM_NONE;
        return;
    }
    if (Scr_GetType(0) != SCR_VAR_POINTER || Scr_GetPointerType(0) != SCR_VAR_ENTITY)
        Scr_ParamError(0, "Not an entity");
    state.originEntity = Scr_GetEntity(0)->s.number;
}

// playersetforcecover( on[, direction[, bit 2]] ). jb_mp_s: 0x1019D740
static void ScrCmd_PlayerSetForceCover(scr_entref_t entref)
{
    CoverState &cover = GetPlayerEntity(entref)->client->ps.coverState;
    cover.cover_ex_flags &= ~3u;
    Vec3Clear(cover.force_cover_direction);
    const uint32_t count = Scr_GetNumParam();
    if (!count || !Scr_GetInt(0))
        return;
    cover.cover_ex_flags |= 1;
    if (count > 1)
        Scr_GetVector(1, cover.force_cover_direction);
    if (count < 3 || Scr_GetInt(2))
        cover.cover_ex_flags |= 2;
}

// The methods of any entity in the order of the DLL. jb_mp_s: 0x10554078
static const ScriptMethod s_entityMethods[] = {
    { "attach", ScrCmd_Attach, 0x101A80A0, false },
    { "detach", ScrCmd_Detach, 0x101A7F20, false },
    { "detachall", ScrCmd_DetachAll, 0x101A7EE0, false },
    { "getattachsize", ScrCmd_GetAttachSize, 0x1019CEE0, false },
    { "getattachmodelname", ScrCmd_GetAttachModelName, 0x1019CE40, false },
    { "getattachtagname", ScrCmd_GetAttachTagName, 0x1019CDA0, false },
    { "getattachignorecollision", ScrCmd_GetAttachIgnoreCollision, 0x1019CCC0, false },
    { "getammocount", GScr_GetAmmoCount, 0x101A7430, false },
    { "getclanid", ScrCmd_GetClanId, 0x1019F940, false },
    { "getclanname", ScrCmd_GetClanName, 0x1019F930, false },
    { "hidepart", ScrCmd_ShowPart<true>, 0x101A0FD0, false },
    { "showpart", ScrCmd_ShowPart<false>, 0x101A0DF0, false },
    { "showallparts", ScrCmd_ShowAllParts, 0x1019CBF0, false },
    { "linkto", ScrCmd_LinkTo, 0x101A1F20, false },
    { "unlink", ScrCmd_Unlink, 0x1019D860, false },
    { "enablelinkto", ScrCmd_EnableLinkTo, 0x1019CB30, false },
    { "setbroadcast", ScrCmd_SetBroadcast, 0x1019CAE0, false },
    { "setnobaseline", ScrCmd_SetNoBaseline, 0x1019CAA0, false },
    { "getorigin", ScrCmd_GetOrigin, 0x1019F670, false },
    { "getplayervelocity", ScrCmd_GetPlayerVelocity, 0x1019F5F0, false },
    { "geteye", ScrCmd_GetEye, 0x1019F570, false },
    { "useby", ScrCmd_UseBy, 0x101A1950, false },
    { "setstablemissile", Scr_SetStableMissile, 0x1019C030, false },
    { "istouching", ScrCmd_IsTouching, 0x1019C830, false },
    { "noactivatemsgtime", ScrCmd_NoActivateMsgTime, 0x1019C7E0, false },
    { "playsound", ScrCmd_PlaySound, 0x101A7E80, false },
    { "playsoundasmaster", ScrCmd_PlaySoundAsMaster, 0x101A7270, false },
    { "playsoundtoteam", ScrCmd_PlaySoundToTeam, 0x101A7D40, false },
    { "playsoundtoplayer", ScrCmd_PlaySoundToPlayer, 0x101A7CD0, false },
    { "playloopsound", ScrCmd_PlayLoopSound, 0x101A7170, false },
    { "playloopsoundtoplayer", ScrCmd_PlayLoopSoundToPlayer, 0x101A7000, false },
    { "stoploopsound", ScrCmd_StopLoopSound, 0x1019C6F0, false },
    { "stoploopsoundtoplayer", ScrCmd_StopLoopSoundToPlayer, 0x1019C560, false },
    { "playrumbleonentity", Scr_NothingMethod, 0x10197660, false },
    { "playrumblelooponentity", Scr_NothingMethod, 0x10197650, false },
    { "stoprumble", Scr_NothingMethod, 0x10197640, false },
    { "delete", ScrCmd_Delete, 0x101A1880, false },
    { "setblinkrate", ScrCmd_SetBlinkRate, 0x1019C4D0, false },
    { "setmodel", ScrCmd_SetModel, 0x101A7C00, false },
    { "getnormalhealth", ScrCmd_GetNormalHealth, 0x1019C400, false },
    { "setnormalhealth", ScrCmd_SetNormalHealth, 0x1019C2F0, false },
    { "show", ScrCmd_Show, 0x1019C2B0, false },
    { "hide", ScrCmd_Hide, 0x1019C260, false },
    { "laseron", ScrCmd_Laser<true>, 0x1019C220, false },
    { "laseroff", ScrCmd_Laser<false>, 0x1019C1E0, false },
    { "showtoplayer", ScrCmd_ShowToPlayer, 0x1019C150, false },
    { "setcontents", ScrCmd_SetContents, 0x1019C0C0, false },
    { "setcursorhint", GScr_SetCursorHint, 0x101A0BF0, false },
    { "sethintstring", GScr_SetHintString, 0x101A6E90, false },
    { "setbondawareness", ScrCmd_SetBondAwareness, 0x1019BFE0, false },
    { "usetriggerrequirelookat", GScr_UseTriggerRequireLookAt, 0x1019BF60, false },
    { "shellshock", GScr_ShellShock, 0x101A2D00, false },
    { "gettagorigin", GScr_GetTagOrigin, 0x101A23C0, false },
    { "gettagangles", GScr_GetTagAngles, 0x101A2360, false },
    { "stopshellshock", GScr_StopShellShock, 0x1019D5E0, false },
    { "setdepthoffield", GScr_SetDepthOfField, 0x1019D250, false },
    { "viewkick", GScr_ViewKick, 0x1019D0E0, false },
    { "localtoworldcoords", GScr_LocalToWorldCoords, 0x1019E000, false },
    { "worldtolocalcoords", GScr_WorldToLocalCoords, 0x1019DC70, false },
    { "setrightarc", GScr_SetArc<0, 1>, 0x1019BB40, false },
    { "setleftarc", GScr_SetArc<1, 1>, 0x1019BAB0, false },
    { "settoparc", GScr_SetArc<0, 0>, 0x1019BA10, false },
    { "setbottomarc", GScr_SetArc<1, 0>, 0x1019B980, false },
    { "radiusdamage", GScr_EntityRadiusDamage, 0x101A87E0, false },
    { "detonate", GScr_Detonate, 0x101A8300, false },
    { "damageconetrace", GScr_DamageConeTrace, 0x101A24F0, false },
    { "sightconetrace", GScr_SightConeTrace, 0x101A24D0, false },
    { "getentitynumber", GScr_GetEntityNumber, 0x1019BEF0, false },
    { "enablegrenadetouchdamage", GScr_GrenadeTouchDamage<true>, 0x1019BE70, false },
    { "disablegrenadetouchdamage", GScr_GrenadeTouchDamage<false>, 0x1019BDF0, false },
    { "enablegrenadebounce", ScrCmd_GrenadeBounce<true>, 0x1019BDB0, false },
    { "disablegrenadebounce", ScrCmd_GrenadeBounce<false>, 0x1019BD70, false },
    { "enableaimassist", GScr_AimAssist<true>, 0x1019BC60, false },
    { "disableaimassist", GScr_AimAssist<false>, 0x1019BBE0, false },
    { "placespawnpoint", GScr_PlaceSpawnPoint, 0x1019B680, false },
    { "updatescores", GScr_UpdateScores, 0x1019B600, false },
    { "setteamfortrigger", GScr_SetTeamForTrigger, 0x1019DB30, false },
    { "clientclaimtrigger", GScr_ClientClaimTrigger, 0x1019B030, false },
    { "clientreleasetrigger", GScr_ClientReleaseTrigger, 0x1019AF30, false },
    { "releaseclaimedtrigger", GScr_ReleaseClaimedTrigger, 0x1019AE90, false },
    { "getstat", GScr_GetStat, 0x1019B290, false },
    { "setstat", GScr_SetStat, 0x1019B140, false },
    { "sendleaderboards", GScr_SendLeaderboards, 0x1019B3D0, false },
    { "setlbstatmapping", ScrCmd_SetLbStatMapping, 0x1019B460, false },
    { "setmovespeedscale", ScrCmd_SetMoveSpeedScale, 0x1019D7E0, false },
    { "logstring", Scr_NothingMethod, 0x101976D0, false },
    { "playeranimscriptevent", ScrCmd_PlayerAnimScriptEvent, 0x1019F6E0, false },
    { "playersetforcecover", ScrCmd_PlayerSetForceCover, 0x1019D740, false },
    { "isblindaiming", ScrCmd_IsBlindAiming, 0x1019D6D0, false },
    { "isincover", ScrCmd_IsInCover, 0x1019D670, false },
    { "missile_settarget", GScr_MissileSetTarget, 0x1019BCE0, false },
    { "startragdoll", GScr_StartRagdoll, 0x1019AB70, false },
    { "isragdoll", GScr_IsRagdoll, 0x1019AB00, false },
    { "getcorpseanim", GScr_GetCorpseAnim, 0x1019A9B0, false },
    { "setuseable", GScr_SetUseable, 0x1019AA70, false },
    { "gettargetanim", ScrCmd_GetTargetAnim, 0x1019D980, false },
    { "getselfanim", ScrCmd_GetSelfAnim, 0x1019D910, false },
    { "hasperkrevive", ScrCmd_HasPerkNumber<19>, 0x1019D850, false },
    { "hasperkselfrevive", ScrCmd_HasPerkNumber<20>, 0x1019D840, false },
    { "hasperkproxmine", ScrCmd_HasPerkNumber<3>, 0x1019D830, false },
    { "hasperkextrafrags", ScrCmd_HasPerkNumber<5>, 0x1019D820, false },
    { "hasperkextraspecial", ScrCmd_HasPerkNumber<10>, 0x1019D810, false },
    { "itemweaponsetammo", ScrCmd_ItemWeaponSetAmmo, 0x101A0800, false },
    { "customcamera_push", ScrCmd_CustomCamera_Push<0>, 0x1018C500, false },
    { "customcamera_pop", ScrCmd_CustomCamera_Pop<0>, 0x1018BA90, false },
    { "customcamera_checkcollisions", ScrCmd_CustomCamera_CheckCollisions, 0x1018B130, false },
    { "customcamera_freeze", ScrCmd_CustomCamera_Freeze, 0x1018BA80, false },
    { "customcamera_unfreeze", ScrCmd_CustomCamera_UnFreeze, 0x1018BA70, false },
    { "customcamera_change", ScrCmd_CustomCamera_Change<0>, 0x1018C4F0, false },
    { "customcamera_setdof", ScrCmd_CustomCamera_SetDoF<0>, 0x1018BA60, false },
    { "customcamera_setfov", ScrCmd_CustomCamera_SetFov<0>, 0x1018BA50, false },
    { "securitycustomcamera_push", ScrCmd_CustomCamera_Push<1>, 0x1018C4E0, false },
    { "securitycustomcamera_pop", ScrCmd_CustomCamera_Pop<1>, 0x1018BA40, false },
    { "securitycustomcamera_change", ScrCmd_CustomCamera_Change<1>, 0x1018C4D0, false },
    { "securitycustomcamera_setdof", ScrCmd_CustomCamera_SetDoF<1>, 0x1018BA30, false },
    { "securitycustomcamera_setfov", ScrCmd_CustomCamera_SetFov<1>, 0x1018BA20, false },
};

const ScriptMethod *Entity_GetMethod(const char *name)
{
    for (const ScriptMethod &method : s_entityMethods)
    {
        if (strcmp(method.name, name) == 0)
            return &method;
    }
    return nullptr;
}

} // namespace qos
