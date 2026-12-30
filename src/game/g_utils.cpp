#include "g_dvars.h"
#include "g_local.h"

#include "bgame/bg_math.h"
#include "database/zone/zone_registry.h"
#include "xanim/dobj_management.h"
#include "xanim/xanim_math.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace anim_math;

gameImport_t gi;
gentity_t g_entities[MAX_GENTITIES];
gclient_t g_clients[MAX_CLIENTS];

// 0x11A3DC60: the models of CS_MODELS
static XModel *s_models[CS_MODELS_COUNT];

static constexpr int32_t CHANNEL_SERVER = 15;
static constexpr int32_t CHANNEL_PARSE_SCRIPT = 24;

void G_SetImports(const gameImport_t &imports)
{
    // A table of function pointers and nothing else.
    const auto *const functions = (void *const *)&imports;
    for (size_t i = 0; i < sizeof(imports) / sizeof(void *); ++i)
    {
        if (!functions[i])
        {
            if (imports.error)
                imports.error("G_SetImports: a function is missing");
            abort();
        }
    }
    gi = imports;
}

void G_ScriptErrorReturned()
{
    gi.error("a script error came back to the builtin");
    abort();
}

// ---- config strings ----

static void G_ToLower(const char *from, char *to, size_t size)
{
    size_t i = 0;
    for (; from[i] && i + 1 < size; ++i)
        to[i] = from[i] >= 'A' && from[i] <= 'Z' ? (char)(from[i] + 32) : from[i];
    to[i] = 0;
}

static bool G_EqualNoCase(const char *a, const char *b)
{
    return _stricmp(a, b) == 0;
}

// Localized strings are told apart by case, all other names are not.
// jb_mp_s: 0x10190680
int32_t G_FindConfigstringIndex(const char *name, int32_t start, int32_t max, bool create, const char *errormsg)
{
    if (!name || !*name)
        return 0;

    int32_t i = 1;
    for (; i < max; ++i)
    {
        const char *const text = gi.getConfigstring(start + i);
        if (!text[0])
            break;
        if (start < 667 ? strcmp(text, name) == 0 : G_EqualNoCase(text, name))
            return i;
    }
    if (!create)
    {
        if (errormsg)
            Scr_Error(va("%s \"%s\" not precached", errormsg, name));
        return 0;
    }
    if (i == max)
    {
        G_Printf("G_FindConfigstringIndex: overflow...\n");
        G_Printf("Dumping these %i Config Strings:\n", max);
        for (int32_t j = 1; j < max; ++j)
            G_Printf("%i: %s\n", j, gi.getConfigstring(start + j));
        G_Error("\x15G_FindConfigstringIndex: overflow (%d): '%s'", start, name);
    }
    gi.setConfigstring(start + i, name);
    return i;
}


// jb_mp_s: 0x10190F70
int32_t G_LocalizedStringIndex(const char *string)
{
    if (!*string)
        return 0;

    bool create = level.initializing != 0;
    const char *errormsg = "localized string";
    if (!create)
    {
        if (!loc_warnings.current.enabled)
            create = true;
        else if (!loc_warningsAsErrors.current.enabled)
            errormsg = nullptr;
    }
    int32_t index = G_FindConfigstringIndex(string, CS_LOCALIZED_STRINGS, CS_LOCALIZED_STRINGS_COUNT, create, errormsg);
    if (!index && !create && loc_warnings.current.enabled && !loc_warningsAsErrors.current.enabled)
    {
        index = G_FindConfigstringIndex(string, CS_LOCALIZED_STRINGS, CS_LOCALIZED_STRINGS_COUNT, true,
            "localized string");
        if (index)
            gi.printWarning(CHANNEL_PARSE_SCRIPT, va("WARNING: %s \"%s\" not precached\n", "localized string", string));
    }
    return index;
}

// jb_mp_s: 0x10190DB0
int32_t G_MaterialIndex(const char *name)
{
    char lower[1024];
    G_ToLower(name, lower, sizeof(lower));
    return G_FindConfigstringIndex(lower, CS_SERVER_MATERIALS, CS_SERVER_MATERIALS_COUNT, level.initializing != 0,
        "shader");
}

// jb_mp_s: 0x101905B0
int32_t G_ModelIndex(const char *name)
{
    if (!*name)
        return 0;
    int32_t i = 1;
    for (; i < CS_MODELS_COUNT; ++i)
    {
        const char *const text = gi.getConfigstring(CS_MODELS + i);
        if (!text[0])
            break;
        if (G_EqualNoCase(text, name))
            return i;
    }
    if (!level.initializing)
        Scr_Error(va("model '%s' not precached", name));
    if (i == CS_MODELS_COUNT)
        G_Error("\x15G_ModelIndex: overflow");
    s_models[i] = DB_FindXAsset<XModel>(ASSET_TYPE_XMODEL, name);
    gi.setConfigstring(CS_MODELS + i, name);
    return i;
}

XModel *G_GetModel(int32_t index)
{
    return index > 0 && index < CS_MODELS_COUNT ? s_models[index] : nullptr;
}

const char *G_ModelName(int32_t index)
{
    return index > 0 && index < CS_MODELS_COUNT ? gi.getConfigstring(CS_MODELS + index) : "";
}

void G_OverrideModel(int32_t modelIndex, const char *modelName)
{
    s_models[modelIndex] = DB_FindXAsset<XModel>(ASSET_TYPE_XMODEL, modelName);
}

// jb_mp_s: 0x10190CC0
int32_t G_TagIndex(const char *name)
{
    return G_FindConfigstringIndex(name, CS_TAGS, CS_TAGS_COUNT, true, nullptr);
}

int32_t G_EffectIndex(const char *name)
{
    return G_FindConfigstringIndex(name, CS_EFFECT_NAMES, CS_EFFECT_NAMES_COUNT, level.initializing != 0, "effect");
}

// jb_mp_s: 0x10190BB0
int32_t G_ShellShockIndex(const char *name)
{
    return G_FindConfigstringIndex(name, CS_SHELLSHOCKS, CS_SHELLSHOCKS_COUNT, true, nullptr);
}

// jb_mp_s: 0x10190AB0
int32_t G_SoundAliasIndex(const char *name)
{
    return G_FindConfigstringIndex(name, CS_SOUND_ALIASES, CS_SOUND_ALIASES_COUNT, true, nullptr);
}

// jb_mp_s: 0x10190810
void G_SetModel(gentity_t *ent, const char *modelName)
{
    ent->model = *modelName ? (uint8_t)G_ModelIndex(modelName) : 0;
}

// ---- making and freeing ----

// jb_mp_s: 0x1018D8C0
void G_InitGentity(gentity_t *ent)
{
    ent->nextFree = nullptr;
    ent->r.inuse = true;
    Scr_SetString(&ent->classname, SL_FindString("noclass"));
    ent->s.number = (int32_t)(ent - g_entities);
    ent->r.ownerNum = ENTITYNUM_NONE;
    ent->eventTime = 0;
    ent->freeAfterEvent = 0;
}

// jb_mp_s: 0x1018D780
void G_PrintEntities()
{
    for (int32_t i = 0; i < level.num_entities; ++i)
    {
        const gentity_t &ent = g_entities[i];
        const char *const classname = SL_ConvertToString(ent.classname);
        G_Printf("%4i: '%s', origin: %f %f %f\n", i, classname ? classname : "", ent.r.currentOrigin[0],
            ent.r.currentOrigin[1], ent.r.currentOrigin[2]);
    }
}

// An entity is used again only after half a second, so that clients see it go away.
// jb_mp_s: 0x101903E0
gentity_t *G_Spawn()
{
    gentity_t *ent = level.firstFreeEnt;
    if (ent && (level.time - ent->eventTime >= FRAMETIME_MAX_FREE_DELAY || level.num_entities >= MAX_NORMAL_ENTITIES))
    {
        level.firstFreeEnt = ent->nextFree;
        if (!level.firstFreeEnt)
            level.lastFreeEnt = nullptr;
        ent->nextFree = nullptr;
    }
    else
    {
        if (level.num_entities == MAX_NORMAL_ENTITIES)
        {
            G_PrintEntities();
            G_Error("\x15G_Spawn: no free entities");
        }
        ent = &g_entities[level.num_entities++];
        gi.locateGameData();
    }
    G_InitGentity(ent);
    return ent;
}

// jb_mp_s: 0x1018D570
void G_FreeEntityRefs(gentity_t *ent)
{
    const int32_t entnum = ent->s.number;
    for (int32_t i = 0; i < level.num_entities; ++i)
    {
        gentity_t &other = g_entities[i];
        if (!other.r.inuse)
            continue;
        if (other.parent == ent)
            other.parent = nullptr;
        if (other.r.ownerNum == entnum)
        {
            other.r.ownerNum = ENTITYNUM_NONE;
            if (other.s.eType == ET_MG42)
                other.active = 0;
        }
        if (other.s.groundEntityNum == entnum)
            other.s.groundEntityNum = ENTITYNUM_NONE;
    }
    for (int32_t i = 0; i < com_playerSlots; ++i)
    {
        gentity_t &player = g_entities[i];
        if (!player.r.inuse || !player.client)
            continue;
        if (player.client->lookAtEntity == ent)
            player.client->lookAtEntity = nullptr;
        if (player.client->useHoldEntity == entnum)
            player.client->useHoldEntity = ENTITYNUM_NONE;
        if (player.client->ps.cursorHintEntIndex == entnum)
            player.client->ps.cursorHintEntIndex = ENTITYNUM_NONE;
    }
    for (gentity_t *&cue : level.droppedWeaponCue)
    {
        if (cue == ent)
            cue = nullptr;
    }
    if (g_dobjSkelHooks.freeEntity)
        g_dobjSkelHooks.freeEntity(entnum, true);
    Missile_FreeAttractorRefs(ent);
}

// jb_mp_s: 0x1018DC30
void G_FreeEntity(gentity_t *ent)
{
    G_EntUnlink(ent);
    while (ent->tagChildren)
        G_EntUnlink(ent->tagChildren);
    SV_UnlinkEntity(ent);

    if (const DObj_s *const obj = G_GetEntDObj(ent); obj && obj->tree)
        XAnimClearTree(obj->tree);
    Com_SafeServerDObjFree(ent->s.number);
    G_FreeEntityRefs(ent);

    if (ent->pTurretInfo)
        G_FreeTurret(ent);
    if (ent->s.eType == ET_PLAYER_CORPSE)
        PlayerCorpse_Free(ent);

    Scr_FreeEntity(ent);
    Scr_FreeEntityNum((uint32_t)ent->s.number, SCR_CLASS_ENTITY);

    const int32_t useCount = ent->useCount;
    memset((void *)ent, 0, sizeof(*ent));
    ent->eventTime = level.time;

    if (ent - level.gentities >= com_playerSlots + com_corpseSlots)
    {
        if (level.lastFreeEnt)
            level.lastFreeEnt->nextFree = ent;
        else
            level.firstFreeEnt = ent;
        level.lastFreeEnt = ent;
    }
    ent->useCount = useCount + 1;
}

// The bodies take turns on a few entities behind the clients.
// jb_mp_s: 0x1018DDC0
gentity_t *G_SpawnPlayerClone()
{
    gentity_t *const ent = &g_entities[com_playerSlots + level.currentPlayerClone];
    level.currentPlayerClone = (level.currentPlayerClone + 1) % com_corpseSlots;
    const uint32_t eFlags = ~ent->s.lerp.eFlags & EF_TELEPORT_BIT;
    if (ent->r.inuse)
        G_FreeEntity(ent);
    G_InitGentity(ent);
    ent->s.lerp.eFlags = eFlags;
    ent->s.lerp.useCount = ent->useCount + 1;
    return ent;
}

// jb_mp_s: 0x101AAE30
void G_FreeEntities()
{
    for (int32_t i = 0; i < level.num_entities; ++i)
    {
        if (g_entities[i].r.inuse)
            G_FreeEntity(&g_entities[i]);
    }
    if (g_entities[ENTITYNUM_WORLD].r.inuse)
        G_FreeEntity(&g_entities[ENTITYNUM_WORLD]);
    level.num_entities = 0;
    level.firstFreeEnt = nullptr;
    level.lastFreeEnt = nullptr;
}

gentity_t *G_WorldEntity()
{
    return &g_entities[ENTITYNUM_WORLD];
}

// ---- events ----

// jb_mp_s: 0x101904B0
gentity_t *G_TempEntity(const float *origin, entity_event_t event)
{
    gentity_t *const ent = G_Spawn();
    ent->s.eType = ET_EVENTS + event;
    Scr_SetString(&ent->classname, SL_FindString("tempEntity"));
    ent->eventTime = level.time;
    ent->r.eventTime = level.time;
    ent->freeAfterEvent = 1;
    const float snapped[3] = { (float)(int32_t)origin[0], (float)(int32_t)origin[1], (float)(int32_t)origin[2] };
    G_SetOrigin(ent, snapped);
    SV_LinkEntity(ent);
    return ent;
}

// jb_mp_s: 0x1018D390
void G_AddEvent(gentity_t *ent, entity_event_t event, int32_t eventParm)
{
    if (gclient_t *const client = ent->client)
    {
        client->ps.events[client->ps.eventSequence & (MAX_EVENTS - 1)] = event;
        client->ps.eventParms[client->ps.eventSequence & (MAX_EVENTS - 1)] = eventParm;
        client->ps.eventSequence = (uint8_t)(client->ps.eventSequence + 1);
    }
    else
    {
        ent->s.events[ent->s.eventSequence & (MAX_EVENTS - 1)] = event;
        ent->s.eventParms[ent->s.eventSequence & (MAX_EVENTS - 1)] = eventParm;
        ent->s.eventSequence = (uint8_t)(ent->s.eventSequence + 1);
    }
    ent->eventTime = level.time;
    ent->r.eventTime = level.time;
}

// jb_mp_s: 0x1018D520
void G_AddPredictableEvent(gentity_t *ent, entity_event_t event, int32_t eventParm)
{
    if (!ent->client || !event)
        return;
    playerState_t &ps = ent->client->ps;
    ps.events[ps.eventSequence & (MAX_EVENTS - 1)] = (uint8_t)event;
    ps.eventParms[ps.eventSequence & (MAX_EVENTS - 1)] = (uint8_t)eventParm;
    ps.eventSequence = (uint8_t)(ps.eventSequence + 1);
}

gentity_t *G_PlaySoundAlias(gentity_t *ent, int32_t index)
{
    if (!index)
        return nullptr;
    gentity_t *const temp = G_TempEntity(ent->r.currentOrigin, EV_SOUND_ALIAS);
    temp->s.eventParm = index;
    return temp;
}

// ---- place ----

static void G_SetStationary(trajectory_t *trajectory, const float *base)
{
    Vec3Copy(base, trajectory->trBase);
    trajectory->trType = TR_STATIONARY;
    trajectory->trTime = 0;
    trajectory->trDuration = 0;
    Vec3Clear(trajectory->trDelta);
}

// jb_mp_s: 0x1018D340
void G_SetOrigin(gentity_t *ent, const float *origin)
{
    G_SetStationary(&ent->s.lerp.pos, origin);
    if (origin != ent->r.currentOrigin)
        Vec3Copy(origin, ent->r.currentOrigin);
}

// jb_mp_s: 0x1018D2F0
void G_SetAngle(gentity_t *ent, const float *angles)
{
    G_SetStationary(&ent->s.lerp.apos, angles);
    if (angles != ent->r.currentAngles)
        Vec3Copy(angles, ent->r.currentAngles);
}

void G_EntToWorldOrientation(gentity_t *ent, float axis[4][3])
{
    AnglesToAxis(ent->r.currentAngles, axis);
    Vec3Copy(ent->r.currentOrigin, axis[3]);
}

// ---- the animated object ----

DObj_s *G_GetEntDObj(const gentity_t *ent)
{
    return Com_GetServerDObj(ent->s.number);
}

static int32_t Destructible_SetupDObj(gentity_t *ent, DObjModel_s *models, int32_t count);

// jb_mp_s: 0x10190830
void G_DObjUpdate(gentity_t *ent)
{
    if (ent->client)
        return; // a player's object is made from his client state

    DObj_s *const oldObj = G_GetEntDObj(ent);
    DObjPlayer *const player = oldObj ? DObjUnattachPlayer(oldObj) : nullptr;
    Com_SafeServerDObjFree(ent->s.number);
    if (!ent->model)
    {
        G_UpdateTagInfoOfChildren(ent, false);
        return;
    }

    DObjModel_s models[DOBJ_MAX_SUBMODELS]{};
    uint32_t count = 1;
    models[0].model = s_models[ent->model];
    switch (ent->s.eType)
    {
    case ET_GENERAL:
    case ET_SCRIPTMOVER:
    case ET_PLANE:
    case ET_MG42:
        ent->s.index = ent->model;
        break;
    case ET_VEHICLE:
    case ET_HELICOPTER:
        ent->s.un2.anonymous = ent->model;
        break;
    default:
        break;
    }

    for (int32_t i = 0; i < MAX_ENTITY_ATTACHMENTS && ent->attachModelNames[i]; ++i)
    {
        models[count].model = s_models[ent->attachModelNames[i]];
        models[count].boneName = ent->attachTagNames[i];
        models[count].ignoreCollision = (ent->attachIgnoreCollision >> i & 1) != 0;
        ++count;
    }

    if (ent->s.eType == ET_ITEM)
    {
        const WeaponDef *const weapDef = gi.getWeaponDef(ent->s.index);
        for (int32_t i = 0; i < WEAPON_ATTACHMENT_COUNT; ++i)
        {
            if (!weapDef->attachModel[i])
                continue;
            models[count].model = weapDef->attachModel[i];
            models[count].boneName = SL_FindLowercaseString(weapDef->szAttachTag[i]);
            models[count].ignoreCollision = true;
            ++count;
        }
        if (weapDef->rocketModel && weapDef->szBulletTagFormat)
        {
            for (int32_t round = 1; round <= weapDef->iClipSize && count < DOBJ_MAX_SUBMODELS; ++round)
            {
                char tag[64];
                snprintf(tag, sizeof(tag), weapDef->szBulletTagFormat, round);
                models[count].model = weapDef->rocketModel;
                models[count].boneName = SL_FindLowercaseString(tag);
                models[count].ignoreCollision = true;
                ++count;
            }
        }
    }
    count = Destructible_SetupDObj(ent, models, count);

    DObj_s *const obj = Com_ServerDObjCreate(models, count, nullptr, ent->s.number);
    DObjSetHidePartBits(obj, ent->s.partBits);
    G_UpdateTagInfoOfChildren(ent, true);
    if (player)
        DObjAttachPlayer(obj, player);
}

// jb_mp_s: 0x10116A10
static int32_t Destructible_GetStage(const DestructibleDef *def, int32_t pieceIndex, int32_t health)
{
    const DestructiblePiece &piece = def->pieces[pieceIndex];
    const float maxHealth = (float)piece.health;
    int32_t stage = 0;
    while ((float)health < piece.models[stage].breakHealth * maxHealth)
    {
        if (!piece.models[stage].model)
            return pieceIndex == 0 ? stage - 1 : -1;
        if (++stage >= MAX_DESTRUCTIBLE_MODELS)
            return -1;
    }
    return piece.models[stage].model ? stage : -1;
}

// jb_mp_s: 0x101C7610
static int32_t Destructible_SetupDObj(gentity_t *ent, DObjModel_s *models, int32_t count)
{
    if ((ent->s.lerp.eFlags & 0x100) == 0 || !ent->s.index)
        return count;
    const char *const defName = gi.getConfigstring(CS_DESTRUCTIBLEDEFS + ent->s.index);
    auto *const def = defName && *defName
        ? (DestructibleDef *)DB_FindXAssetHeader(ASSET_TYPE_DESTRUCTIBLEDEF, defName, true)
        : nullptr;
    if (!def || def->numPieces <= 0)
        return count;
    const bool existed = ent->destructible != nullptr;
    if (!existed)
    {
        ent->destructible = new destructible_t();
        ent->destructible->entnum = ent->s.number;
        ent->destructible->def = def;
        ent->health = def->pieces[0].health;
    }
    for (int32_t i = 0; i < def->numPieces && i < 32; ++i)
    {
        if (!existed)
            ent->destructible->pieceHealth[i] = (int16_t)def->pieces[i].health;
        const int32_t stage = Destructible_GetStage(def, i, ent->destructible->pieceHealth[i]);
        if (stage < 0)
            continue;
        XModel *const model = def->pieces[i].models[stage].model;
        if (i == 0)
            models[0].model = model;
        else if (count < DOBJ_MAX_SUBMODELS)
        {
            models[count].model = model;
            models[count].boneName = def->pieces[i].parentBoneName
                ? SL_FindLowercaseString(def->pieces[i].parentBoneName)
                : models[0].boneName;
            models[count].ignoreCollision = false;
            ++count;
        }
    }
    ent->takedamage = true;
    return count;
}

// jb_mp_s: 0x101C7A80
bool G_Destructible_Damage(gentity_t *targ, int32_t damage, int32_t modelIndex, int32_t mod)
{
    if (!targ->destructible || !targ->destructible->def)
        return false;
    DestructibleDef *const def = targ->destructible->def;
    int32_t pieceIndex = 0;
    if (modelIndex > 0)
    {
        int32_t attached = 0;
        while (attached < MAX_ENTITY_ATTACHMENTS && targ->attachModelNames[attached])
            ++attached;
        pieceIndex = modelIndex - attached;
        for (int32_t i = 1; i < def->numPieces && i < 32; ++i)
        {
            if (Destructible_GetStage(def, i, targ->destructible->pieceHealth[i]) < 0)
                ++pieceIndex;
            if (pieceIndex == i)
                break;
        }
        if (pieceIndex < 0 || pieceIndex >= def->numPieces || pieceIndex >= 32)
            return false;
    }
    const DestructiblePiece &piece = def->pieces[pieceIndex];
    const float scale = (mod == MOD_EXPLOSIVE || mod == MOD_GRENADE || mod == MOD_GRENADE_SPLASH
        || mod == MOD_PROJECTILE || mod == MOD_PROJECTILE_SPLASH)
        ? piece.explosiveDamageScale
        : piece.bulletDamageScale;
    const int32_t scaled = (int32_t)(scale * (float)damage);
    const int32_t oldHealth = targ->destructible->pieceHealth[pieceIndex];
    const int32_t newHealth = std::max(oldHealth - scaled, -1);
    targ->destructible->pieceHealth[pieceIndex] = (int16_t)newHealth;
    if (Destructible_GetStage(def, pieceIndex, oldHealth) != Destructible_GetStage(def, pieceIndex, newHealth))
    {
        G_DObjUpdate(targ);
        return true;
    }
    return false;
}

// The matrices of a frame come from one buffer that starts again when the time changes.
// jb_mp_s: 0x102F4910
constexpr size_t SKEL_MEMORY_SIZE = 0x80000;
static alignas(16) uint8_t s_skelMemory[SKEL_MEMORY_SIZE];
static size_t s_skelMemoryUsed;
static int32_t s_skelTimeStamp = 1; // 0x112EBD20
static bool s_skelMemoryWarned;

void G_ResetSkelCache()
{
    s_skelMemoryUsed = 0;
    if (++s_skelTimeStamp == 0)
        s_skelTimeStamp = 1;
}

static bool G_PrepareSkel(DObj_s *obj)
{
    if (DObjSkelExists(obj, s_skelTimeStamp))
        return true;
    const size_t size = DObjGetAllocSkelSize(obj);
    if (s_skelMemoryUsed + size > SKEL_MEMORY_SIZE)
    {
        if (!s_skelMemoryWarned)
        {
            s_skelMemoryWarned = true;
            G_PrintWarning("WARNING: SV_SKEL_MEMORY_SIZE exceeded\n");
        }
        G_ResetSkelCache();
    }
    DObjCreateSkel(obj, (DObjAnimMat *)(s_skelMemory + s_skelMemoryUsed), s_skelTimeStamp);
    s_skelMemoryUsed += size;
    return false;
}

// partBits get the parents too. jb_mp_s: 0x1018D820
void G_DObjCalcPose(const gentity_t *ent, uint32_t *partBits)
{
    DObj_s *const obj = G_GetEntDObj(ent);
    if (G_PrepareSkel(obj) && DObjSkelAreBonesUpToDate(obj, partBits))
        return;
    DObjCompleteHierarchyBits(obj, partBits);
    if (const auto controller = entityHandlers[ent->handler].controller)
        controller(ent, partBits);
    const DObjLock lock(obj);
    DObjCalcSkel(obj, partBits);
}

// jb_mp_s: 0x1018DF80
void G_DObjCalcBone(const gentity_t *ent, int32_t boneIndex)
{
    uint32_t partBits[DOBJ_MAX_PART_BITS]{};
    DObjGetHierarchyBits(G_GetEntDObj(ent), boneIndex, partBits);
    G_DObjCalcPose(ent, partBits);
}

int32_t G_GetBoneIndex(const gentity_t *ent, scrString_t tagName)
{
    const DObj_s *const obj = G_GetEntDObj(ent);
    uint8_t index = 254;
    if (!obj || !DObjGetBoneIndex(obj, tagName, &index))
        return -1;
    return index;
}

// jb_mp_s: 0x1018E5B0
const DObjAnimMat *G_DObjGetLocalBoneIndexMatrix(const gentity_t *ent, int32_t boneIndex)
{
    G_DObjCalcBone(ent, boneIndex);
    return &G_GetEntDObj(ent)->skel.mat[boneIndex];
}

// jb_mp_s: 0x1018E5F0
const DObjAnimMat *G_DObjGetLocalTagMatrix(const gentity_t *ent, scrString_t tagName)
{
    const int32_t boneIndex = G_GetBoneIndex(ent, tagName);
    return boneIndex < 0 ? nullptr : G_DObjGetLocalBoneIndexMatrix(ent, boneIndex);
}

static void G_LocalMatrixToWorld(const gentity_t *ent, const DObjAnimMat *mat, float tagMat[4][3])
{
    float entAxis[3][3];
    float boneAxis[3][3];
    AnglesToAxis(ent->r.currentAngles, entAxis);
    ConvertQuatToMat(mat->quat, mat->transWeight, boneAxis);
    MatrixMultiply(boneAxis, entAxis, tagMat);
    MatrixTransformVector(mat->trans, entAxis, tagMat[3]);
    Vec3Add(tagMat[3], ent->r.currentOrigin, tagMat[3]);
}

// jb_mp_s: 0x1018F2F0
void G_DObjGetWorldBoneIndexMatrix(const gentity_t *ent, int32_t boneIndex, float tagMat[4][3])
{
    G_LocalMatrixToWorld(ent, G_DObjGetLocalBoneIndexMatrix(ent, boneIndex), tagMat);
}

// jb_mp_s: 0x1018FB40
bool G_DObjGetWorldTagMatrix(const gentity_t *ent, scrString_t tagName, float tagMat[4][3])
{
    const DObjAnimMat *const mat = G_DObjGetLocalTagMatrix(ent, tagName);
    if (!mat)
        return false;
    G_LocalMatrixToWorld(ent, mat, tagMat);
    return true;
}

// jb_mp_s: 0x1018F850
void G_DObjGetWorldBoneIndexPos(const gentity_t *ent, int32_t boneIndex, float *pos)
{
    const DObjAnimMat *const mat = G_DObjGetLocalBoneIndexMatrix(ent, boneIndex);
    float entAxis[3][3];
    AnglesToAxis(ent->r.currentAngles, entAxis);
    MatrixTransformVector(mat->trans, entAxis, pos);
    Vec3Add(pos, ent->r.currentOrigin, pos);
}

// jb_mp_s: 0x1018F9E0
bool G_DObjGetWorldTagPos(const gentity_t *ent, scrString_t tagName, float *pos)
{
    const int32_t boneIndex = G_GetBoneIndex(ent, tagName);
    if (boneIndex < 0)
        return false;
    G_DObjGetWorldBoneIndexPos(ent, boneIndex, pos);
    return true;
}

// ---- attached models ----

// jb_mp_s: 0x101911F0
bool G_EntAttach(gentity_t *ent, const char *modelName, scrString_t tagName, bool ignoreCollision, bool update)
{
    // The DLL takes a model off that is there already and says so.
    if (G_EntDetach(ent, modelName, tagName, true))
        G_Printf("Attaching model %s to tag %u when it already exists on the entitity.\n", modelName, tagName);

    int32_t slot = 0;
    while (ent->attachModelNames[slot])
    {
        if (++slot >= MAX_ENTITY_ATTACHMENTS)
            return false;
    }
    const int32_t modelIndex = G_ModelIndex(modelName);
    if (!modelIndex)
        return false;
    ent->attachModelNames[slot] = (uint8_t)modelIndex;
    Scr_SetString(&ent->attachTagNames[slot], tagName);
    if (ignoreCollision)
        ent->attachIgnoreCollision |= 1u << slot;
    if (update)
        G_DObjUpdate(ent);
    return true;
}

// jb_mp_s: 0x101910C0
bool G_EntDetach(gentity_t *ent, const char *modelName, scrString_t tagName, bool update)
{
    if (!*modelName)
        return false;
    int32_t slot = 0;
    for (; slot < MAX_ENTITY_ATTACHMENTS; ++slot)
    {
        if (ent->attachModelNames[slot] && ent->attachTagNames[slot] == tagName
            && G_EqualNoCase(G_ModelName(ent->attachModelNames[slot]), modelName))
            break;
    }
    if (slot == MAX_ENTITY_ATTACHMENTS)
        return false;

    Scr_SetString(&ent->attachTagNames[slot], 0);
    for (; slot < MAX_ENTITY_ATTACHMENTS - 1; ++slot)
    {
        ent->attachModelNames[slot] = ent->attachModelNames[slot + 1];
        ent->attachTagNames[slot] = ent->attachTagNames[slot + 1];
        if (ent->attachIgnoreCollision >> (slot + 1) & 1)
            ent->attachIgnoreCollision |= 1u << slot;
        else
            ent->attachIgnoreCollision &= ~(1u << slot);
    }
    ent->attachModelNames[slot] = 0;
    ent->attachTagNames[slot] = 0;
    ent->attachIgnoreCollision &= ~(1u << slot);
    if (update)
        G_DObjUpdate(ent);
    return true;
}

// jb_mp_s: 0x10191070
void G_EntDetachAll(gentity_t *ent)
{
    for (int32_t i = 0; i < MAX_ENTITY_ATTACHMENTS; ++i)
    {
        ent->attachModelNames[i] = 0;
        Scr_SetString(&ent->attachTagNames[i], 0);
    }
    ent->attachIgnoreCollision = 0;
    G_DObjUpdate(ent);
}

// ---- links ----

// jb_mp_s: 0x1018DB00
static bool G_EntLinkToInternal(gentity_t *ent, gentity_t *parent, scrString_t tagName)
{
    G_EntUnlink(ent);
    int32_t index = -1;
    if (tagName)
    {
        if (!G_GetEntDObj(parent))
            return false;
        index = G_GetBoneIndex(parent, tagName);
        if (index < 0)
            return false;
    }
    for (const gentity_t *checkEnt = parent;;)
    {
        if (checkEnt == ent)
            return false;
        if (!checkEnt->tagInfo)
            break;
        checkEnt = checkEnt->tagInfo->parent;
    }

    auto *const tagInfo = new tagInfo_t{};
    tagInfo->parent = parent;
    Scr_SetString(&tagInfo->name, tagName);
    tagInfo->next = parent->tagChildren;
    tagInfo->index = index;
    parent->tagChildren = ent;
    ent->tagInfo = tagInfo;

    if (ent->client)
    {
        if (ent->client->ps.pm_type == PM_NORMAL)
            ent->client->ps.pm_type = PM_NORMAL_LINKED;
        else if (ent->client->ps.pm_type == PM_DEAD)
            ent->client->ps.pm_type = PM_DEAD_LINKED;
    }
    return true;
}

// jb_mp_s: 0x1018D950
void G_EntUnlink(gentity_t *ent)
{
    tagInfo_t *const tagInfo = ent->tagInfo;
    if (!tagInfo)
        return;
    G_SetOrigin(ent, ent->r.currentOrigin);
    G_SetAngle(ent, ent->r.currentAngles);
    gentity_t *const parent = tagInfo->parent;
    if (ent->client)
    {
        SetClientViewAngle(ent, ent->r.currentAngles);
        ent->r.currentAngles[0] = 0.0f;
        if (ent->client->ps.pm_flags & PMF_VEHICLE_ATTACHED)
        {
            ent->r.ownerNum = ENTITYNUM_NONE;
            ent->client->ps.pm_flags &= ~PMF_VEHICLE_ATTACHED;
            ent->client->ps.eFlags &= ~0x80u;
            ent->client->ps.viewlocked_entNum = ENTITYNUM_NONE;
        }
    }

    gentity_t **link = &parent->tagChildren;
    while (*link != ent)
        link = &(*link)->tagInfo->next;
    *link = tagInfo->next;
    ent->tagInfo = nullptr;

    if (ent->client)
    {
        if (ent->client->ps.pm_type == PM_NORMAL_LINKED)
            ent->client->ps.pm_type = PM_NORMAL;
        else if (ent->client->ps.pm_type == PM_DEAD_LINKED)
            ent->client->ps.pm_type = PM_DEAD;
    }
    Scr_SetString(&tagInfo->name, 0);
    delete tagInfo;
}

bool G_IsMousetrapEntity(int32_t entnum)
{
    return entnum >= 0 && entnum < MAX_GENTITIES && g_entities[entnum].classname == SL_FindString("mousetrap");
}

// After the model of the parent changed: finds the bones again, or drops the child.
// jb_mp_s: 0x1018DEE0
void G_UpdateTagInfoOfChildren(gentity_t *parent, bool hasDObj)
{
    gentity_t *next;
    for (gentity_t *child = parent->tagChildren; child; child = next)
    {
        tagInfo_t *const tagInfo = child->tagInfo;
        next = tagInfo->next;
        if (!tagInfo->name)
        {
            tagInfo->index = -1;
            continue;
        }
        if (hasDObj)
            tagInfo->index = G_GetBoneIndex(tagInfo->parent, tagInfo->name);
        if (!hasDObj || tagInfo->index < 0)
            G_EntUnlink(child);
    }
}

// jb_mp_s: 0x1018E000
void G_CalcTagParentAxis(gentity_t *ent, float parentAxis[4][3])
{
    const tagInfo_t *const tagInfo = ent->tagInfo;
    gentity_t *const parent = tagInfo->parent;
    if (tagInfo->index < 0)
        G_EntToWorldOrientation(parent, parentAxis);
    else
        G_DObjGetWorldBoneIndexMatrix(parent, tagInfo->index, parentAxis);
}

static void MatrixInverseTransform43(const float in[3], const float axis[4][3], float *out)
{
    float delta[3];
    Vec3Sub(in, axis[3], delta);
    MatrixTransposeTransformVector(delta, axis, out);
}

static void MatrixTranspose(const float in[3][3], float out[3][3])
{
    for (int32_t i = 0; i < 3; ++i)
    {
        for (int32_t j = 0; j < 3; ++j)
            out[i][j] = in[j][i];
    }
}

// The present place of the entity, relative to its parent.
// jb_mp_s: 0x1018EE70
void G_CalcTagAxis(gentity_t *ent, bool anglesOnly)
{
    float parentAxis[4][3];
    float invParentAxis[3][3];
    float axis[3][3];
    G_CalcTagParentAxis(ent, parentAxis);
    AnglesToAxis(ent->r.currentAngles, axis);
    MatrixTranspose(parentAxis, invParentAxis);
    MatrixMultiply(axis, invParentAxis, ent->tagInfo->axis);
    if (!anglesOnly)
        MatrixInverseTransform43(ent->r.currentOrigin, parentAxis, ent->tagInfo->axis[3]);
}

void G_VectoAngles(const float *vec, float *angles)
{
    bg_math::vectoangles(vec, angles);
}

// jb_mp_s: 0x1026CDF0
void G_AxisToAngles(const float axis[3][3], float *angles)
{
    constexpr double DEG_TO_RAD = 0.01745329238474369;
    bg_math::vectoangles(axis[0], angles);
    // What is left of the turned second vector is the roll.
    const float *const left = axis[1];
    const float yaw = (float)((double)-angles[1] * DEG_TO_RAD);
    float c = (float)std::cos((double)yaw);
    float s = (float)std::sin((double)yaw);
    const float x = (float)((double)left[0] * c - (double)left[1] * s);
    const float y = (float)((double)left[0] * s + (double)left[1] * c);
    const float pitch = (float)((double)-angles[0] * DEG_TO_RAD);
    c = (float)std::cos((double)pitch);
    s = (float)std::sin((double)pitch);
    const float turned[3] = { (float)((double)left[2] * s + (double)x * c), y,
        (float)((double)left[2] * c - (double)x * s) };
    const float roll = bg_math::vectosignedpitch(turned);
    if (y >= 0.0f)
        angles[2] = -roll;
    else
        angles[2] = (roll >= 0.0f ? -180.0f : 180.0f) + roll;
}

// jb_mp_s: 0x1018E650
void G_SetFixedLink(gentity_t *ent, int32_t type)
{
    float parentAxis[4][3];
    G_CalcTagParentAxis(ent, parentAxis);
    const tagInfo_t *const tagInfo = ent->tagInfo;

    MatrixTransformVector(tagInfo->axis[3], parentAxis, ent->r.currentOrigin);
    Vec3Add(ent->r.currentOrigin, parentAxis[3], ent->r.currentOrigin);
    if (type == 2)
        return;

    float axis[3][3];
    MatrixMultiply(tagInfo->axis, parentAxis, axis);
    float angles[3];
    G_AxisToAngles(axis, angles);
    if (type == 0)
    {
        Vec3Copy(angles, ent->r.currentAngles);
    }
    else
    {
        ent->r.currentAngles[1] = angles[1];
    }
}

// jb_mp_s: 0x10190230
void G_GeneralLink(gentity_t *ent)
{
    G_SetFixedLink(ent, 0);
    G_SetOrigin(ent, ent->r.currentOrigin);
    G_SetAngle(ent, ent->r.currentAngles);
    ent->s.lerp.pos.trType = TR_INTERPOLATE;
    ent->s.lerp.apos.trType = TR_INTERPOLATE;
    SV_LinkEntity(ent);
}

// Part of ScrCmd_LinkTo, jb_mp_s: 0x101A1F20
bool G_EntLinkTo(gentity_t *ent, gentity_t *parent, scrString_t tagName)
{
    if (!G_EntLinkToInternal(ent, parent, tagName))
        return false;
    G_CalcTagAxis(ent, false);
    return true;
}

// jb_mp_s: 0x1018DE80
bool G_EntLinkToWithOffset(gentity_t *ent, gentity_t *parent, scrString_t tagName, const float *originOffset,
    const float *anglesOffset)
{
    if (!G_EntLinkToInternal(ent, parent, tagName))
        return false;
    AnglesToAxis(anglesOffset, ent->tagInfo->axis);
    Vec3Copy(originOffset, ent->tagInfo->axis[3]);
    return true;
}

// ---- random numbers ----

int32_t G_rand()
{
    return rand();
}

float G_random()
{
    return (float)rand() / 32768.0f;
}

float G_crandom()
{
    return G_random() * 2.0f - 1.0f;
}

float G_flrand(float minimum, float maximum)
{
    return minimum + (maximum - minimum) * G_random();
}

int32_t G_irand(int32_t minimum, int32_t maximum)
{
    return minimum + (maximum - minimum) * rand() / 32768;
}

} // namespace qos
