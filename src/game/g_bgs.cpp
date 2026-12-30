// The state of the player animations on the server, and the models of the players and their corpses.

#include "g_dvars.h"
#include "g_local.h"
#include "g_public.h"

#include "bgame/bg_cover.h"
#include "bgame/bg_playertypes.h"
#include "bgame/bg_public.h"
#include "xanim/dobj.h"
#include "xanim/dobj_management.h"
#include "xanim/xanim.h"
#include "xanim/xanim_math.h"
#include "database/zone/zone_registry.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

bgs_t level_bgs; // 0x11A05FE8
static clientInfo_t s_corpseInfo[MAX_BODY_ENTITIES]; // 0x11A38354
static bool s_usePlayerAnims;

void G_UsePlayerAnims(bool enabled)
{
    s_usePlayerAnims = enabled;
}

// ---- the functions that the shared code calls ----

static void *G_AllocAnimMemory(size_t size)
{
    return calloc(1, size);
}

static void G_FreeAnimMemory(void *memory, size_t)
{
    free(memory);
}

static XModel *G_GetPlayerXModel(const char *name)
{
    return DB_FindXAsset<XModel>(ASSET_TYPE_XMODEL, name);
}

static void G_CreateDObj(DObjModel_s *models, int32_t numModels, XAnimTree_s *tree, int32_t entNum, int32_t,
    clientInfo_t *)
{
    Com_ServerDObjCreate(models, (uint32_t)numModels, tree, entNum);
}

static DObj_s *G_GetDObj(int32_t entNum, int32_t)
{
    return Com_GetServerDObj(entNum);
}

static void G_SafeDObjFree(int32_t entNum, int32_t)
{
    Com_SafeServerDObjFree(entNum);
}

// jb_mp_s: 0x10190080
static bool G_GetTagAxis(int32_t, int32_t entNum, uint32_t tagName, bool world, float (*axisAndOrigin)[3])
{
    const gentity_t *const ent = &g_entities[entNum];
    if (!G_GetEntDObj(ent))
        return false;
    if (world)
        return G_DObjGetWorldTagMatrix(ent, (scrString_t)tagName, axisAndOrigin);
    const DObjAnimMat *const mat = G_DObjGetLocalTagMatrix(ent, (scrString_t)tagName);
    if (!mat)
        return false;
    anim_math::ConvertQuatToMat(mat->quat, mat->transWeight, axisAndOrigin);
    memcpy(axisAndOrigin[3], mat->trans, sizeof(mat->trans));
    return true;
}

// jb_mp_s: 0x10190150
static bool G_GetTagMat(int32_t entNum, int32_t, uint32_t tagName, bool world, DObjAnimMat *mat)
{
    const gentity_t *const ent = &g_entities[entNum];
    if (!world)
    {
        const DObjAnimMat *const local = G_DObjGetLocalTagMatrix(ent, (scrString_t)tagName);
        if (local)
            *mat = *local;
        return local != nullptr;
    }
    float axis[4][3];
    if (!G_GetEntDObj(ent) || !G_DObjGetWorldTagMatrix(ent, (scrString_t)tagName, axis))
        return false;
    anim_math::AxisToQuat(axis, mat->quat);
    memcpy(mat->trans, axis[3], sizeof(mat->trans));
    mat->transWeight = 2.0f;
    return true;
}

static bool G_GetEntityOriginAngles(int32_t, int32_t entNum, float *origin, float *angles)
{
    const gentity_t &ent = g_entities[entNum];
    memcpy(origin, ent.r.currentOrigin, sizeof(ent.r.currentOrigin));
    memcpy(angles, ent.r.currentAngles, sizeof(ent.r.currentAngles));
    return true;
}

// ENTITYNUM_NONE: there is none
static int32_t G_FindEntityByTargetname(int32_t, uint32_t targetname)
{
    for (int32_t i = 0; i < level.num_entities; ++i)
    {
        if (g_entities[i].r.inuse && targetname && g_entities[i].targetname == targetname)
            return i;
    }
    return ENTITYNUM_NONE;
}

// jb_mp_s: 0x101AAFF0
static void G_BgsNotify(int32_t entNum, int32_t classnum, uint32_t name, int32_t paramCount, ...)
{
    va_list args;
    va_start(args, paramCount);
    for (int32_t i = 0; i < paramCount; ++i)
        Scr_AddConstString((scrString_t)va_arg(args, uint32_t));
    va_end(args);
    Scr_NotifyNum((uint32_t)entNum, (uint32_t)classnum, (scrString_t)name, (uint32_t)paramCount);
}

static void G_SetBgsFunctions()
{
    level_bgs.anim_user = 1;
    level_bgs.isServer = true;
    level_bgs.getXModel = G_GetPlayerXModel;
    level_bgs.createDObj = G_CreateDObj;
    level_bgs.getDObj = G_GetDObj;
    level_bgs.safeDObjFree = G_SafeDObjFree;
    level_bgs.allocXAnim = G_AllocAnimMemory;
    level_bgs.weaponChanged = Weapon_Changed;
    level_bgs.getTagMat = G_GetTagMat;
    level_bgs.isInFirstPerson = [](int32_t, int32_t) { return false; };
    level_bgs.unknown_160508 = nullptr;
    level_bgs.getEntityState = [](int32_t, int32_t entNum) { return &g_entities[entNum].s; };
    level_bgs.getEntityOriginAngles = G_GetEntityOriginAngles;
    level_bgs.findEntityByTargetname = G_FindEntityByTargetname;
    level_bgs.getTagAxis = G_GetTagAxis;
    level_bgs.getLocalClientNum = [](const pmove_t *) { return -1; };
    level_bgs.unknown_160532 = nullptr;
    level_bgs.notify = G_BgsNotify;
    bg_hooksFindScriptString = [](const char *text) { return (uint32_t)SL_FindString(text); };
    level_bgs.playSound = [](int32_t, int32_t, const float *, const char *) {};
    level_bgs.unknown_160544 = [](int32_t, int32_t, float, float, float, float) {};
    level_bgs.unknown_160548 = [](int32_t, int32_t, float) {};
}

// ---- loading ----

static void G_FreeAnimTrees()
{
    const auto freeTree = [](XAnimTree_s **tree) {
        if (*tree)
            XAnimFreeTree(*tree, G_FreeAnimMemory);
        *tree = nullptr;
    };
    for (clientInfo_t &ci : level_bgs.clientinfo)
    {
        freeTree(&ci.pXAnimTree);
        freeTree(&ci.pXAnimTreeShadow);
    }
    for (clientInfo_t &ci : s_corpseInfo)
        freeTree(&ci.pXAnimTree);
}

// The part of 0x101ACA10 that is about bgs.
void G_InitBgs(bool restart)
{
    G_SetBgsFunctions();
    if (restart)
        return;
    G_FreeAnimTrees();
    memset(&level_bgs.animScriptData, 0, sizeof(level_bgs.animScriptData));
    memset(&level_bgs.generic_human, 0, sizeof(level_bgs.generic_human));
    level_bgs.animScriptData.soundAlias = [](const char *) { return 0; };
    level_bgs.animScriptData.playSoundAlias = [](int32_t, int32_t) {};
    if (!s_usePlayerAnims)
    {
        G_PrintWarning("SUQOS: the player animations are not connected (G_UsePlayerAnims): the players of the server "
                       "stand still\n");
        return;
    }
    BG_LoadPlayerAnims();
    XAnim_s *const anims = level_bgs.generic_human.anims;
    for (clientInfo_t &ci : level_bgs.clientinfo)
    {
        ci.pXAnimTree = XAnimCreateTree(anims, G_AllocAnimMemory);
        ci.pXAnimTreeShadow = XAnimCreateTree(anims, G_AllocAnimMemory);
    }
    for (clientInfo_t &ci : s_corpseInfo)
        ci.pXAnimTree = XAnimCreateTree(anims, G_AllocAnimMemory);
}

void G_ShutdownBgs()
{
    for (int32_t i = 0; i < com_playerSlots; ++i)
        G_FreeClientAnims(i);
}

void G_SetBgsTime()
{
    level_bgs.time = level.time;
    level_bgs.latestSnapshotTime = level.time;
    level_bgs.frametime = level.frametime;
}

// ---- the clients ----

// Of a new client; only his trees stay.
void G_ResetClientInfo(int32_t clientNum)
{
    clientInfo_t &ci = level_bgs.clientinfo[clientNum];
    XAnimTree_s *const tree = ci.pXAnimTree;
    XAnimTree_s *const shadow = ci.pXAnimTreeShadow;
    memset((void *)&ci, 0, sizeof(ci));
    ci.pXAnimTree = tree;
    ci.pXAnimTreeShadow = shadow;
    ci.infoValid = 1;
    ci.nextValid = 1;
}

// The cover animations of a client who leaves.
void G_FreeClientAnims(int32_t clientNum)
{
    coverBGInfo_t &cover = level_bgs.clientinfo[clientNum].cover;
    Cover_FreeAnimData(&cover);
    cover.flags |= 4;
}

void G_UpdateClientInfoName(int32_t clientNum, const char *name, team_t team)
{
    clientInfo_t &ci = level_bgs.clientinfo[clientNum];
    ci.clientNum = clientNum;
    snprintf(ci.name, sizeof(ci.name), "%s", name);
    ci.team = team;
}

static bool TakeName(char (&to)[64], const char *from)
{
    if (!from)
        from = "";
    if (strcmp(to, from) == 0)
        return false;
    snprintf(to, sizeof(to), "%s", from);
    return true;
}

// jb_mp_s: 0x101952F0
bool G_UpdateClientInfo(gentity_t *ent)
{
    gclient_t *const client = ent->client;
    clientInfo_t &ci = level_bgs.clientinfo[ent->s.clientNum];
    clientState_t &cs = client->sess.cs;
    cs.modelindex = ent->model;
    bool changed = TakeName(ci.model, ent->model ? G_ModelName(ent->model) : "");
    for (int32_t i = 0; i < MAX_ATTACHED_MODELS; ++i)
    {
        const int32_t model = ent->attachModelNames[i];
        if (!model)
        {
            changed |= ci.attachModelNames[i][0] != 0;
            ci.attachModelNames[i][0] = 0;
            ci.attachTagNames[i][0] = 0;
            cs.attachModelIndex[i] = 0;
            cs.attachTagIndex[i] = 0;
            continue;
        }
        const char *const tag = ent->attachTagNames[i] ? SL_ConvertToString(ent->attachTagNames[i]) : "";
        cs.attachModelIndex[i] = model;
        changed |= TakeName(ci.attachModelNames[i], G_ModelName(model));
        cs.attachTagIndex[i] = G_TagIndex(tag);
        changed |= TakeName(ci.attachTagNames[i], tag);
    }
    if (changed)
        ci.dobjDirty = 1;
    if (client->ps.pm_flags & PMF_VEHICLE_ATTACHED)
        G_Error("SUQOS: players in vehicles are not written yet (0x10167620)");
    cs.attachedVehEntNum = ENTITYNUM_NONE;
    cs.attachedVehSlotIndex = 0;
    return changed;
}

// The part of ClientEndFrame (0x10196700) that is about the model.
void G_UpdatePlayerModel(gentity_t *ent, bool)
{
    const playerState_t &ps = ent->client->ps;
    clientInfo_t &ci = level_bgs.clientinfo[ent->s.clientNum];
    ci.lerpMoveDir = (float)ent->s.lerp.u.player.movementDir;
    ci.bobSway.adsFrac = ps.fWeaponPosFrac;
    memcpy(ci.playerAngles, ps.viewangles, sizeof(ci.playerAngles));
    memcpy(ci.velocity, ps.velocity, sizeof(ci.velocity));
    ci.cover.speedXY = std::sqrt(ci.velocity[0] * ci.velocity[0] + ci.velocity[1] * ci.velocity[1]);
    ci.cover.bobCycle = ps.bobCycle;
    BG_BobSway_Update(&ci, &ent->s, level.time, (ps.pm_flags & PMF_SPRINTING) != 0);
    BG_UpdatePlayerDObj(-1, Com_GetServerDObj(ent->s.number), &ent->s, &ci, ent->attachIgnoreCollision);
    if (ps.coverState.flags & COVER_IN_COVER)
        Cover_UpdateAnims(-1, &ent->s, &ci, level.frametime);
    else if (level_bgs.animScriptData.animTree && Com_GetServerDObj(ent->s.number))
        BG_PlayerAnimation(-1, &ent->s, &ci);
}

static void G_AnimateCorpse(gentity_t *corpse, clientInfo_t &ci)
{
    BG_UpdatePlayerDObj(-1, Com_GetServerDObj(corpse->s.number), &corpse->s, &ci, 0);
    if (level_bgs.animScriptData.animTree && Com_GetServerDObj(corpse->s.number))
        BG_PlayerAnimation(-1, &corpse->s, &ci);
}

// A new corpse takes the state of the player; it gets its model when it runs. The part of 0x1015F550.
void G_UpdateCorpseModel(gentity_t *, int32_t corpseIndex, int32_t clientNum)
{
    clientInfo_t &ci = s_corpseInfo[corpseIndex];
    const clientInfo_t &from = level_bgs.clientinfo[clientNum];
    XAnimTree_s *const tree = ci.pXAnimTree;
    ci = from;
    ci.pXAnimTree = tree;
    ci.pXAnimTreeShadow = nullptr;
    ci.cover.animData = nullptr;
    if (tree)
    {
        XAnimClearTree(tree);
        if (from.pXAnimTree)
            XAnimCloneAnimTree(from.pXAnimTree, tree);
    }
}

// jb_mp_s: 0x1016B610
void G_RunCorpseAnimate(gentity_t *corpse, int32_t corpseIndex)
{
    G_AnimateCorpse(corpse, s_corpseInfo[corpseIndex]);
}

const XAnim_s *G_GetCorpseAnims(int32_t corpseIndex)
{
    return s_corpseInfo[corpseIndex].pXAnimTree->anims;
}

// jb_mp_s: 0x10194AF0
void G_PlayerController(const gentity_t *self, uint32_t *partBits)
{
    clientInfo_t &ci = level_bgs.clientinfo[self->s.clientNum];
    DObj_s *const obj = Com_GetServerDObj(self->s.number);
    const bool inCover = self->client && (self->client->ps.coverState.flags & COVER_IN_COVER);
    if (obj && (inCover || BG_Player_DoControllersSetup(&self->s, &ci, level.frametime)))
        BG_Player_DoControllers(&ci.control, obj, partBits);
}

// ---- player types ----

// jb_mp_s: 0x101E6960
void G_SetPlayerTypeHealth(gentity_t *ent)
{
    gclient_t *const client = ent->client;
    const PlayerTypeDef *const type = BG_GetPlayerTypeDef(client->ps.curPlayerType);
    if (!type)
        return;
    client->ps.stats[STAT_MAX_HEALTH] = type->maxHealth;
    client->sess.maxHealth = type->maxHealth;
    client->ps.stats[STAT_HEALTH] = type->maxHealth;
    ent->health = type->maxHealth;
}

} // namespace qos
