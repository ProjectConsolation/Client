#include "g_local.h"

#include "xanim/xanim_math.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace anim_math;

static const float vec3_origin[3]{};

enum triggerSpawnflags_t : int32_t
{
    TRIGGER_NOT_PLAYER = 0x8,
    TRIGGER_ONCE = 0x10,        // is deleted after the first time
    TRIGGER_DAMAGE_ONCE = 0x200,
};

constexpr int32_t TRIGGER_DAMAGE_HEALTH = 32000;
constexpr int32_t NO_HINT_STRING = 255;

// Runs codescripts/delete on the entity.
static void G_DeleteByScript(gentity_t *ent)
{
    Scr_FreeThread((uint16_t)Scr_ExecEntThread(ent, g_scr_data.delete_, 0));
}

// Triggers are notified at the start of the next frame.
// jb_mp_s: 0x1017B550
void G_Trigger(gentity_t *self, gentity_t *other)
{
    if (!g_scriptsRunning)
        return;
    if (level.pendingTriggerListSize == MAX_TRIGGER_INFOS)
    {
        Scr_AddEntity(other);
        Scr_Notify(self, SL_FindString("trigger"), 1);
        return;
    }
    trigger_info_t &info = level.pendingTriggerList[level.pendingTriggerListSize++];
    info.entnum = (uint16_t)self->s.number;
    info.otherEntnum = (uint16_t)other->s.number;
    info.useCount = self->useCount;
    info.otherUseCount = other->useCount;
}

// jb_mp_s: 0x1017B320
static bool InitTriggerModel(gentity_t *self, const char *what)
{
    if (!SV_SetBrushModelBounds(self))
    {
        G_PrintWarning("Killing %s at (%f %f %f) because the brush model is invalid.\n", what, self->s.lerp.pos.trBase[0],
            self->s.lerp.pos.trBase[1], self->s.lerp.pos.trBase[2]);
        G_FreeEntity(self);
        return false;
    }
    self->s.lerp.eFlags |= 1;
    self->r.contents = 0x405C0008;
    self->r.svFlags = SVF_NOCLIENT;
    if (!self->model)
        self->s.lerp.eFlags |= 0x20;
    return true;
}

// jb_mp_s: 0x1017B220
static void InitTriggerWait(gentity_t *ent, int32_t spawnflag)
{
    if (!level.spawnVar.spawnVarsValid)
        return;
    float wait;
    if (G_SpawnFloat("wait", "", &wait) && wait <= 0.0f)
        ent->spawnflags |= spawnflag;
}

// Who sets it off, from the spawnflags. jb_mp_s: 0x1017B1D0
static void InitTriggerContents(gentity_t *ent)
{
    ent->r.contents = 0;
    if (!(ent->spawnflags & TRIGGER_NOT_PLAYER))
        ent->r.contents = CONTENTS_TRIGGER_TOUCH;
    if (ent->spawnflags & 1)
        ent->r.contents |= 0x40000;
    if (ent->spawnflags & 2)
        ent->r.contents |= 0x80000;
    if (ent->spawnflags & 4)
        ent->r.contents |= 0x100000;
}

// ---- touch ----

// jb_mp_s: 0x1017BD50
void Touch_Multi(gentity_t *self, gentity_t *other, int32_t)
{
    G_Trigger(self, other);
    if (self->spawnflags & TRIGGER_ONCE)
        G_DeleteByScript(self);
}

// jb_mp_s: 0x1017B4D0
void SP_trigger_multiple(gentity_t *ent)
{
    ent->handler = ENT_HANDLER_TRIGGER_MULTIPLE;
    InitTriggerWait(ent, TRIGGER_ONCE);
    if (!InitTriggerModel(ent, "trigger"))
        return;
    InitTriggerContents(ent);
    SV_LinkEntity(ent);
}

// jb_mp_s: 0x1017B450
void SP_trigger_once(gentity_t *ent)
{
    ent->spawnflags |= TRIGGER_ONCE;
    ent->handler = ENT_HANDLER_TRIGGER_MULTIPLE;
    if (!InitTriggerModel(ent, "trigger"))
        return;
    InitTriggerContents(ent);
    SV_LinkEntity(ent);
}

static void InitTriggerCylinder(gentity_t *ent, float radius, float minz, float maxz, uint8_t shape)
{
    ent->r.mins[0] = -radius;
    ent->r.mins[1] = -radius;
    ent->r.mins[2] = minz;
    ent->r.maxs[0] = radius;
    ent->r.maxs[1] = radius;
    ent->r.maxs[2] = maxz;
    ent->handler = ENT_HANDLER_TRIGGER_MULTIPLE;
    ent->r.svFlags = SVF_NOCLIENT | shape;
}

// By the map or by the script: spawn( "trigger_radius", origin, spawnflags, radius, height ).
// jb_mp_s: 0x1017BEC0
void SP_trigger_radius(gentity_t *ent)
{
    float radius;
    float height;
    const float *const origin = ent->r.currentOrigin;
    if (level.spawnVar.spawnVarsValid)
    {
        if (!G_SpawnFloat("radius", "", &radius))
            G_Error("%s", va("radius not specified for trigger_radius at (%g %g %g)", origin[0], origin[1], origin[2]));
        if (!G_SpawnFloat("height", "", &height))
            G_Error("%s", va("height not specified for trigger_radius at (%g %g %g)", origin[0], origin[1], origin[2]));
    }
    else
    {
        if (Scr_GetNumParam() < 5)
            Scr_Error("USAGE: spawn( \"trigger_radius\", <origin>, <spawnflags>, <radius>, <height> )");
        radius = Scr_GetFloat(3);
        height = Scr_GetFloat(4);
    }
    InitTriggerCylinder(ent, radius, 0.0f, height, SVF_TRIGGER_CYLINDER);
    InitTriggerWait(ent, TRIGGER_ONCE);
    InitTriggerContents(ent);
    SV_LinkEntity(ent);
    ent->r.contents |= CONTENTS_TRIGGER_USE;
    ent->trigger.singleUserEntIndex = ENTITYNUM_NONE;
    ent->s.un2.anonymous = 0;
    ent->s.un1.eventParm2 = NO_HINT_STRING;
}

// A cylinder without top and bottom. jb_mp_s: 0x1017BD90
void SP_trigger_disk(gentity_t *ent)
{
    float radius;
    const float *const origin = ent->r.currentOrigin;
    if (!G_SpawnFloat("radius", "", &radius))
        G_Error("%s", va("radius not specified for trigger_radius at (%g %g %g)", origin[0], origin[1], origin[2]));
    InitTriggerCylinder(ent, radius + 64.0f, -100000.0f, 100000.0f, SVF_TRIGGER_DISK);
    InitTriggerWait(ent, TRIGGER_ONCE);
    InitTriggerContents(ent);
    SV_LinkEntity(ent);
}

// jb_mp_s: 0x1017B280
void SP_trigger_lookat(gentity_t *ent)
{
    if (!InitTriggerModel(ent, "trigger_lookat"))
        return;
    ent->r.contents = 0x20000000;
    SV_LinkEntity(ent);
}

// ---- hurt ----

enum hurtSpawnflags_t : int32_t
{
    HURT_START_OFF = 0x1,
    HURT_SLOW = 0x10, // once in a second, otherwise in every frame
    HURT_ONCE = 0x20,
};

// jb_mp_s: 0x1017B480
void SP_trigger_hurt(gentity_t *ent)
{
    if (!InitTriggerModel(ent, "trigger"))
        return;
    if (!ent->damage)
        ent->damage = 5;
    ent->r.contents = 0x405C0008;
    ent->handler = ent->spawnflags & HURT_START_OFF ? ENT_HANDLER_TRIGGER_HURT : ENT_HANDLER_TRIGGER_HURT_TOUCH;
}

// jb_mp_s: 0x1017C0D0
void hurt_touch(gentity_t *self, gentity_t *other, int32_t)
{
    if (!other->takedamage || self->trigger.timestamp > level.time)
        return;
    G_Trigger(self, other);
    self->trigger.timestamp = level.time + (self->spawnflags & HURT_SLOW ? 1000 : 50);
    G_Damage(other, self, self, nullptr, nullptr, self->damage, 0, MOD_TRIGGER_HURT, -1, HITLOC_NONE, 0, 0, 0);
    if (self->spawnflags & HURT_ONCE)
        self->handler = ENT_HANDLER_TRIGGER_HURT;
}

// On and off. jb_mp_s: 0x1017B1B0
void hurt_use(gentity_t *self, gentity_t *, gentity_t *)
{
    self->handler = self->handler == ENT_HANDLER_TRIGGER_HURT_TOUCH ? ENT_HANDLER_TRIGGER_HURT
                                                                     : ENT_HANDLER_TRIGGER_HURT_TOUCH;
}

// ---- damage ----

// jb_mp_s: 0x1017B3B0
void SP_trigger_damage(gentity_t *ent)
{
    G_SpawnInt("accumulate", "0", &ent->trigger.accumulate);
    G_SpawnInt("threshold", "0", &ent->trigger.threshold);
    ent->health = TRIGGER_DAMAGE_HEALTH;
    ent->takedamage = true;
    ent->handler = ENT_HANDLER_TRIGGER_DAMAGE;
    InitTriggerWait(ent, TRIGGER_DAMAGE_ONCE);
    if (InitTriggerModel(ent, "trigger"))
        SV_LinkEntity(ent);
}

// The spawnflags name kinds of damage that do not count. jb_mp_s: 0x1017B130
static bool Respond_trigger_damage(const gentity_t *ent, int32_t mod)
{
    const int32_t flags = ent->spawnflags;
    if ((flags & 0x1) && mod == MOD_PISTOL_BULLET)
        return false;
    if ((flags & 0x2) && mod == MOD_RIFLE_BULLET)
        return false;
    if ((flags & 0x4) && mod >= MOD_GRENADE && mod <= MOD_PROJECTILE_SPLASH)
        return false;
    if ((flags & 0x8) && ((mod >= MOD_GRENADE && mod <= MOD_PROJECTILE_SPLASH) || mod == MOD_EXPLOSIVE))
        return false;
    if ((flags & 0x10) && (mod == MOD_GRENADE_SPLASH || mod == MOD_PROJECTILE_SPLASH))
        return false;
    if ((flags & 0x20) && mod == MOD_MELEE)
        return false;
    return !(flags & 0x100) || (mod != MOD_UNKNOWN && (mod <= MOD_FLASHBANG || mod > MOD_TRIGGER_HURT));
}

// mod -1: used, not hit. jb_mp_s: 0x1017B5D0
void Activate_trigger_damage(gentity_t *self, gentity_t *other, int32_t damage, int32_t mod)
{
    if (self->trigger.threshold > 0 && damage < self->trigger.threshold)
        return;
    if (!Respond_trigger_damage(self, mod))
        return;
    if (self->trigger.accumulate && TRIGGER_DAMAGE_HEALTH - self->health < self->trigger.accumulate)
        return;
    if (mod != -1)
        G_Trigger(self, other);
    self->health = TRIGGER_DAMAGE_HEALTH;
    if (self->spawnflags & TRIGGER_DAMAGE_ONCE)
        G_DeleteByScript(self);
}

// jb_mp_s: 0x1017BD30
void Use_trigger_damage(gentity_t *self, gentity_t *other, gentity_t *)
{
    Activate_trigger_damage(self, other, self->trigger.accumulate + 1, -1);
}

// jb_mp_s: 0x1017BCF0
void Pain_trigger_damage(gentity_t *self, gentity_t *attacker, int32_t damage, const float *, int32_t mod,
    const float *, hitLocation_t, int32_t)
{
    Activate_trigger_damage(self, attacker, damage, mod);
    if (!self->trigger.accumulate)
        self->health = TRIGGER_DAMAGE_HEALTH;
}

// jb_mp_s: 0x1017BCB0
void Die_trigger_damage(gentity_t *self, gentity_t *, gentity_t *attacker, int32_t damage, const float *, int32_t mod, int32_t,
    const float *, hitLocation_t, int32_t)
{
    Activate_trigger_damage(self, attacker, damage, mod);
    if (!self->trigger.accumulate)
        self->health = TRIGGER_DAMAGE_HEALTH;
}

// The notify "damage" that every entity gets, in the order of its parameters.
static void G_NotifyTriggerDamage(gentity_t *self, gentity_t *activator, const float *dir, int32_t damage, int32_t mod)
{
    Scr_AddString(g_modNames[mod]);
    Scr_AddVector(vec3_origin);
    Scr_AddVector(dir);
    Scr_AddEntity(activator);
    Scr_AddInt(damage);
    Scr_Notify(self, SL_FindString("damage"), 5);
}

static void G_LineTriggerDamage(gentity_t *activator, const float *start, const float *end, int32_t damage, int32_t mod,
    bool grenade)
{
    float mins[3];
    float maxs[3];
    float dir[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        mins[i] = std::fmin(start[i], end[i]);
        maxs[i] = std::fmax(start[i], end[i]);
    }
    Vec3Sub(end, start, dir);
    const float length = std::sqrt(Vec3Dot(dir, dir));
    if (length > 0.0f)
        Vec3Scale(dir, 1.0f / length, dir);

    int32_t list[MAX_GENTITIES];
    const int32_t count = CM_AreaEntities(mins, maxs, list, MAX_GENTITIES, 0x400000);
    const scrString_t classname = SL_FindString("trigger_damage");
    for (int32_t i = 0; i < count; ++i)
    {
        gentity_t *const ent = &g_entities[list[i]];
        if (ent->classname != classname || (grenade && !(ent->flags & FL_GRENADE_TOUCH_DAMAGE)))
            continue;
        if (!CM_EntityContact(start, end, ent->s.number))
            continue;
        G_NotifyTriggerDamage(ent, activator, dir, damage, mod);
        Activate_trigger_damage(ent, activator, damage, mod);
        if (!ent->trigger.accumulate)
            ent->health = TRIGGER_DAMAGE_HEALTH;
    }
}

// Damage triggers in the way of a bullet. jb_mp_s: 0x1017B970
void G_CheckHitTriggerDamage(gentity_t *activator, const float *start, const float *end, int32_t damage, int32_t mod)
{
    G_LineTriggerDamage(activator, start, end, damage, mod, false);
}

// jb_mp_s: 0x1017B670
void G_GrenadeTouchTriggerDamage(gentity_t *activator, const float *start, const float *end, int32_t damage,
    int32_t mod)
{
    G_LineTriggerDamage(activator, start, end, damage, mod, true);
}

// ---- use ----

extern const char *const g_hintStrings[];

// The number of a cursor hint, 1 to 23; 0 when there is no such hint.
int32_t G_GetHintIndex(const char *name)
{
    for (int32_t i = 1; g_hintStrings[i]; ++i)
    {
        if (_stricmp(name, g_hintStrings[i]) == 0)
            return i;
    }
    return 0;
}

// The slot of a hint text in the config strings, or -1 when all are taken.
int32_t G_GetHintStringIndex(const char *string)
{
    for (int32_t i = 0; i < CS_HINT_STRINGS_COUNT; ++i)
    {
        const char *const text = gi.getConfigstring(CS_HINT_STRINGS + i);
        if (!text[0])
        {
            gi.setConfigstring(CS_HINT_STRINGS + i, string);
            return i;
        }
        if (strcmp(string, text) == 0)
            return i;
    }
    return -1;
}

// jb_mp_s: 0x1016D260
static void trigger_use_shared(gentity_t *self)
{
    if (!SV_SetBrushModelBounds(self))
    {
        G_PrintWarning("Killing trigger_use_shared at (%f %f %f) because the brush model is invalid.\n",
            self->s.lerp.pos.trBase[0], self->s.lerp.pos.trBase[1], self->s.lerp.pos.trBase[2]);
        G_FreeEntity(self);
        return;
    }
    self->r.contents = CONTENTS_TRIGGER_USE;
    SV_LinkEntity(self);
    self->trigger.singleUserEntIndex = ENTITYNUM_NONE;
    self->s.lerp.pos.trType = TR_STATIONARY;
    Vec3Copy(self->r.currentOrigin, self->s.lerp.pos.trBase);
    self->s.lerp.eFlags |= 1;
    self->r.svFlags = SVF_NOCLIENT;
    if (!self->model)
        self->s.lerp.eFlags |= 0x20;
    self->handler = ENT_HANDLER_TRIGGER_USE;

    self->s.un2.anonymous = 2; // HINT_ACTIVATE
    const char *text;
    if (G_SpawnString("cursorhint", "", &text))
    {
        if (_stricmp(text, "HINT_INHERIT") == 0)
            self->s.un2.anonymous = -1;
        else if (const int32_t hint = G_GetHintIndex(text))
            self->s.un2.anonymous = hint;
    }

    self->s.un1.eventParm2 = NO_HINT_STRING;
    if (G_SpawnString("hintstring", "", &text))
    {
        const int32_t index = G_GetHintStringIndex(text);
        if (index < 0)
            G_Error("Too many different hintstring key values on trigger_use entities. Max allowed is %i different "
                    "strings",
                CS_HINT_STRINGS_COUNT);
        self->s.un1.eventParm2 = index;
    }
}

// jb_mp_s: 0x1016D520
void SP_trigger_use(gentity_t *ent)
{
    trigger_use_shared(ent);
}

// Differs only in its class name, which the search for things to use looks at. jb_mp_s: 0x1016D510
void SP_trigger_use_touch(gentity_t *ent)
{
    trigger_use_shared(ent);
}

} // namespace qos
