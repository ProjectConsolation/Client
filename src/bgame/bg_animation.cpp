// The player animation script: reading mp/playeranim_mp.script, and picking animations for what a player does.

#include "bg_local.h"
#include "database/zone/load_menu.h"
#include "database/zone/zone_registry.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace qos
{

using namespace bg_math;

static constexpr char SCRIPT_FILE[] = "mp/playeranim_mp.script";
static constexpr char ANIM_TREE[] = "multiplayer";
constexpr int32_t MAX_WEAPON_STRINGS = 160;
constexpr int32_t MAX_DEFINES_PER_CONDITION = 16;
constexpr int32_t DEFINE_BUFFER_SIZE = 10000;
constexpr int32_t EXTRA_ANIM_TIME = 50;

static BGAnimHooks bg_animHooks;

void BG_SetAnimHooks(const BGAnimHooks &hooks)
{
    bg_animHooks = hooks;
}

// ---- names ----

// jb_mp_s: 0x10556A88. The table of the conditions has the same names.
static const char *const animMoveTypesStr[] = { "** UNUSED **", "IDLE", "IDLECR", "IDLEPRONE", "WALK", "WALKCR",
    "WALKPRONE", "RUN", "RUNCR", "TURNRIGHT", "TURNLEFT", "TURNRIGHTCR", "TURNLEFTCR", "CLIMB_ROOT", "CLIMB_IDLE",
    "CLIMB_UP", "CLIMB_DOWN", "CLIMB_MISC", "CLIMB_GET_ON_TOP", "CLIMB_GET_OFF_TOP", "CLIMB_GET_ON_BOTTOM",
    "CLIMB_GET_OFF_BOTTOM", "SPRINT", "QK_ROOT", "QK_REAR_KILL1", "QK_REAR_KILL2", "QK_REAR_KILL3",
    "QK_FORWARD_KILL1", "QK_FORWARD_KILL2", "QK_FORWARD_KILL3", "QK_REAR_BLOCK1", "QK_REAR_BLOCK2", "QK_REAR_BLOCK3",
    "QK_FORWARD_BLOCK1", "QK_FORWARD_BLOCK2", "QK_FORWARD_BLOCK3", "FLINCH_FORWARD", "FLINCH_BACKWARD", "FLINCH_LEFT",
    "FLINCH_RIGHT", "STUMBLE_FORWARD", "STUMBLE_BACKWARD", "STUMBLE_WALK_FORWARD", "STUMBLE_WALK_BACKWARD",
    "STUMBLE_CROUCH_FORWARD", "STUMBLE_CROUCH_BACKWARD", "STUMBLE_SPRINT_FORWARD", "IDLEFIRSTPERS",
    "IDLECRFIRSTPERS", "IDLEPRONEFIRSTPERS", "WALKFIRSTPERS", "WALKCRFIRSTPERS", "WALKPRONEFIRSTPERS",
    "RUNFIRSTPERS", "RUNCRFIRSTPERS", "TURNRIGHTFIRSTPERS", "TURNLEFTFIRSTPERS", "TURNRIGHTCRFIRSTPERS",
    "TURNLEFTCRFIRSTPERS", nullptr };
static_assert(sizeof(animMoveTypesStr) / sizeof(animMoveTypesStr[0]) == NUM_ANIM_MOVETYPES + 1);

// jb_mp_s: 0x10556C68
static const char *const animEventTypesStr[] = { "PAIN", "DEATH", "HOLDFIRE", "FIREWEAPON", "JUMP", "JUMPBK", "LAND",
    "DROPWEAPON", "RAISEWEAPON", "CLIMBMOUNT", "CLIMBDISMOUNT", "ADS_IN", "ADS_OUT", "RELOAD", "RELOAD_START",
    "RELOAD_END", "CROUCH_TO_PRONE", "PRONE_TO_CROUCH", "STAND_TO_CROUCH", "CROUCH_TO_STAND", "STAND_TO_PRONE",
    "PRONE_TO_STAND", "DOOR_BASH", "MELEEATTACK", "SHELLSHOCK", "SCRIPTEVENT", "SILENCER_ON", "SILENCER_OFF",
    nullptr };
static_assert(sizeof(animEventTypesStr) / sizeof(animEventTypesStr[0]) == NUM_ANIM_EVENTTYPES + 1);

// jb_mp_s: 0x10556A74, 0x10556D50, 0x10557008, 0x10556EE0
static const char *const animStateStr[] = { "COMBAT", nullptr };
static const char *const animBodyPartsStr[] = { "** UNUSED **", "LEGS", "TORSO", "BOTH", nullptr };
static const char *const animParseModesStr[] = { "defines", "animations", "canned_animations", "statechanges",
    "events", nullptr };
static const char *const animConditionsStr[] = { "PLAYERANIMTYPE", "WEAPONCLASS", "MOUNTED", "MOVETYPE", "UNDERHAND",
    "CROUCHING", "FIRING", "WEAPON_POSITION", "STRAFING", "WEAPON", "PLAYER", "EVENT", "TRAVERSAL", "CONTEXT",
    "MODIFIER", "WEAPON_AMMO", "AMMO_CLIP", "WEAPON_ANIM", nullptr };

// jb_mp_s: 0x10556D90, 0x10556D78, 0x10556E00, 0x10556E18, 0x10556E68, 0x10556EC0
static const char *const animWeaponClassStr[] = { "UNARMED", "RIFLE", "MG", "SMG", "SPREAD", "PISTOL", "GRENADE",
    "ROCKETLAUNCHER", "TURRET", "NON-PLAYER", "ITEM", "TASER", "PHONE", nullptr };
static const char *const animConditionMountedStr[] = { "** UNUSED **", "MG42", nullptr };
static const char *const animWeaponPositionStr[] = { "HIP", "ADS", nullptr };
static const char *const animStrafingStr[] = { "NOT", "RIGHT", "FORE_RIGHT", "FORE", "FORE_LEFT", "LEFT", "BACK_LEFT",
    "BACK", "BACK_RIGHT", nullptr };
static const char *const animTraversalStr[] = { "invalid", "beam", "ladder", "ledge", "mantle_40", "mantle_44",
    "mantle_56", "pipe", "transition", "wallhug", nullptr };
static const char *const animWeaponAmmoStr[] = { "EMPTY", "SOME", "FULL", nullptr };

enum animScriptConditionValue_t : int32_t
{
    ANIM_CONDTYPE_BITFLAGS = 0, // one of several
    ANIM_CONDTYPE_VALUE = 1,
    ANIM_CONDTYPE_HASH = 2,        // of a name
    ANIM_CONDTYPE_WEAPON_ANIM = 3, // the weapon in hand has this animation
    ANIM_CONDTYPE_INTEGER = 4,
};

struct animConditionTable_t
{
    animScriptConditionValue_t type;
    const char *const *values; // null: a word after the condition is not read
};

// jb_mp_s: 0x10556F78. The names of player animation types and weapons are only known at run time.
static const animConditionTable_t animConditionsTable[NUM_ANIM_CONDITIONS] = {
    { ANIM_CONDTYPE_BITFLAGS, nullptr }, // BG_GetPlayerAnimTypeName
    { ANIM_CONDTYPE_BITFLAGS, animWeaponClassStr },
    { ANIM_CONDTYPE_VALUE, animConditionMountedStr },
    { ANIM_CONDTYPE_BITFLAGS, animMoveTypesStr },
    { ANIM_CONDTYPE_VALUE, nullptr },
    { ANIM_CONDTYPE_VALUE, nullptr },
    { ANIM_CONDTYPE_VALUE, nullptr },
    { ANIM_CONDTYPE_VALUE, animWeaponPositionStr },
    { ANIM_CONDTYPE_VALUE, animStrafingStr },
    { ANIM_CONDTYPE_VALUE, nullptr }, // g_weaponStrings
    { ANIM_CONDTYPE_VALUE, nullptr },
    { ANIM_CONDTYPE_HASH, nullptr },
    { ANIM_CONDTYPE_VALUE, animTraversalStr },
    { ANIM_CONDTYPE_HASH, nullptr },
    { ANIM_CONDTYPE_HASH, nullptr },
    { ANIM_CONDTYPE_VALUE, animWeaponAmmoStr },
    { ANIM_CONDTYPE_INTEGER, nullptr },
    { ANIM_CONDTYPE_WEAPON_ANIM, nullptr },
};

// jb_mp_s: 0x10273210
uint32_t BG_StringHashValue(const char *name)
{
    int32_t hash = 0;
    for (int32_t i = 0; name[i]; ++i)
        hash += (i + 119) * (int32_t)(char)std::tolower((uint8_t)name[i]);
    return hash == -1 ? 0 : (uint32_t)hash;
}

// ---- the state while a script is read ----

// Weapons that the script names. jb_mp_s: 0x118DD0C0. Used at run time too.
static char g_weaponStrings[MAX_WEAPON_STRINGS][32];
static int32_t g_weaponStringCount;

struct animDefine_t
{
    const char *name;
    uint64_t bits;
};

struct AnimParse
{
    const char *text;
    const char *tokenStart; // for giving a token back
    const char *outerText;  // while text is what FOR_EACH_WEAPON made: where the file goes on
    int32_t outerLine;
    int32_t line;
    int32_t tokenLine;
    char token[1024];
    animScriptData_t *data;
    loadAnim_t *loadAnims; // null in the second pass, when the animations are known
    uint32_t *loadAnimCount;
    int32_t movetype; // of the block that is being read, or 0
    int32_t event;    // or -1
    animDefine_t defines[NUM_ANIM_CONDITIONS][MAX_DEFINES_PER_CONDITION];
    int32_t defineCount[NUM_ANIM_CONDITIONS];
    char defineText[DEFINE_BUFFER_SIZE];
    int32_t defineTextSize;
};
static AnimParse *g_parse;

static loadAnim_t g_loadAnims[MAX_PLAYER_ANIMATIONS];
static uint32_t g_loadAnimCount;

// jb_mp_s: 0x102143E0
[[noreturn]] static void BG_AnimError(const char *format, ...)
{
    char text[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    BG_Error("%s: (%s, line %i)", text, SCRIPT_FILE, g_parse->line);
}

static void BG_ParseForEachWeapon();

// The next word, or null at the end of the file or, without crossLines, of the line. A comma stays with its word.
static char *ParseToken(bool crossLines, bool isTemplate = false)
{
    AnimParse *const p = g_parse;
    p->tokenStart = p->text;
    p->tokenLine = p->line;
    const char *text = p->text;
    int32_t line = p->line;
    for (;;)
    {
        while (*text && (uint8_t)*text <= ' ')
        {
            if (*text == '\n')
            {
                if (!crossLines)
                    return nullptr;
                ++line;
            }
            ++text;
        }
        if (text[0] == '/' && text[1] == '/')
        {
            while (*text && *text != '\n')
                ++text;
        }
        else if (text[0] == '/' && text[1] == '*')
        {
            while (*text && !(text[0] == '*' && text[1] == '/'))
            {
                if (*text == '\n')
                    ++line;
                ++text;
            }
            if (*text)
                text += 2;
        }
        else
        {
            break;
        }
    }
    p->line = line;
    if (!*text)
    {
        p->text = text;
        if (!p->outerText || !crossLines)
            return nullptr;
        p->text = p->outerText;
        p->line = p->outerLine;
        p->outerText = nullptr;
        return ParseToken(crossLines);
    }

    size_t length = 0;
    const auto add = [&](char c) {
        if (length < sizeof(p->token) - 1)
            p->token[length++] = c;
    };
    if (*text == '"')
    {
        ++text;
        while (*text && *text != '"')
            add(*text++);
        if (*text)
            ++text;
    }
    else
    {
        while ((uint8_t)*text > ' ')
            add(*text++);
    }
    p->token[length] = 0;
    p->text = text;
    if (crossLines && !isTemplate && !p->outerText && !_stricmp(p->token, "FOR_EACH_WEAPON"))
    {
        BG_ParseForEachWeapon();
        return ParseToken(crossLines);
    }
    return p->token;
}

static void UngetToken()
{
    g_parse->text = g_parse->tokenStart;
    g_parse->line = g_parse->tokenLine;
}

// The same without going back over the line ends before it. Not for a word in quotes.
static void BackUpToken()
{
    g_parse->text -= std::strlen(g_parse->token);
}

static bool Is(const char *token, const char *name)
{
    return !_stricmp(token, name);
}

// Takes a comma off the end.
static bool StripComma(char *token)
{
    const size_t length = std::strlen(token);
    if (!length || token[length - 1] != ',')
        return false;
    token[length - 1] = 0;
    return true;
}

// jb_mp_s: 0x102154D0
static int32_t BG_IndexForString(const char *token, const char *const *strings, bool allowFail)
{
    for (int32_t i = 0; strings[i]; ++i)
    {
        if (Is(token, strings[i]))
            return i;
    }
    if (!allowFail)
        BG_AnimError("BG_IndexForString: unknown token '%s'", token);
    return -1;
}

const char *BG_GetWeaponString(int32_t index)
{
    return index < g_weaponStringCount ? g_weaponStrings[index] : nullptr;
}

static int32_t BG_FindWeaponString(const char *name)
{
    for (int32_t i = 0; i < g_weaponStringCount; ++i)
    {
        if (Is(name, g_weaponStrings[i]))
            return i;
    }
    return -1;
}

static int32_t BG_AddWeaponString(const char *name)
{
    const int32_t found = BG_FindWeaponString(name);
    if (found != -1)
        return found;
    if (g_weaponStringCount >= MAX_WEAPON_STRINGS)
        BG_AnimError("BG_IndexForString: unknown token '%s'", name);
    snprintf(g_weaponStrings[g_weaponStringCount], sizeof(g_weaponStrings[0]), "%s", name);
    return g_weaponStringCount++;
}

// The number of a word that a condition can have.
static int32_t BG_IndexForConditionValue(int32_t condition, const char *token)
{
    if (condition == ANIM_COND_WEAPON)
        return BG_AddWeaponString(token);
    if (condition == ANIM_COND_PLAYERANIMTYPE)
    {
        for (int32_t i = 0; i < BG_GetNumPlayerAnimTypes(); ++i)
        {
            if (Is(token, BG_GetPlayerAnimTypeName(i)))
                return i;
        }
        BG_AnimError("BG_IndexForString: unknown token '%s'", token);
    }
    return BG_IndexForString(token, animConditionsTable[condition].values, false);
}

// ---- conditions ----

static uint64_t BG_GetConditionBits(int32_t condition, const char *name)
{
    if (Is(name, "all"))
        return ~0ull;
    for (int32_t i = 0; i < g_parse->defineCount[condition]; ++i)
    {
        if (Is(name, g_parse->defines[condition][i].name))
            return g_parse->defines[condition][i].bits;
    }
    return 1ull << BG_IndexForConditionValue(condition, name);
}

// "a AND b MINUS c" up to a comma or the end of the line. jb_mp_s: 0x10215550
static uint64_t BG_ParseConditionBits(int32_t condition)
{
    uint64_t result = 0;
    char current[64] = "";
    bool minus = false;
    bool end = false;
    while (!end)
    {
        char *token = ParseToken(false);
        if (!token || !*token)
        {
            end = true;
            if (!*current)
                break;
            token = g_parse->token;
            *token = 0;
        }
        if (Is(token, ","))
            end = true;
        if (Is(token, "none"))
        {
            result |= 1;
            continue;
        }
        if (Is(token, "none,"))
        {
            result |= 1;
            break;
        }
        const bool isMinus = Is(token, "NOT") || Is(token, "MINUS");
        if (!end && !isMinus && !Is(token, "AND"))
        {
            end = StripComma(token);
            // Names can have more than one word
            const size_t length = std::strlen(current);
            snprintf(current + length, sizeof(current) - length, "%s%s", length ? " " : "", token);
            if (!end)
                continue;
        }
        if (!*current)
        {
            if (end)
                BG_AnimError("BG_ParseConditionBits: unexpected end of condition");
            if (!isMinus)
                BG_AnimError("BG_ParseConditionBits: unexpected '%s'", token);
            minus = true;
            continue;
        }
        const uint64_t bits = BG_GetConditionBits(condition, current);
        result = minus ? result & ~bits : result | bits;
        *current = 0;
        if (isMinus)
            minus = true;
    }
    return result;
}

static char *ParseConditionValue()
{
    char *const token = ParseToken(false);
    if (!token || !*token)
        BG_AnimError("BG_ParseConditions: expected condition value, found end of line");
    return token;
}

// The conditions of one item, on one line. jb_mp_s: 0x10218120
static void BG_ParseConditions(animScriptItem_t *item)
{
    for (;;)
    {
        char *token = ParseToken(false);
        if (!token || !*token)
            break;
        if (Is(token, "default"))
            return;
        const int32_t condition = BG_IndexForString(token, animConditionsStr, false);
        uint64_t value = 0;
        switch (animConditionsTable[condition].type)
        {
        case ANIM_CONDTYPE_BITFLAGS:
            value = BG_ParseConditionBits(condition);
            break;
        case ANIM_CONDTYPE_VALUE:
            if (animConditionsTable[condition].values || condition == ANIM_COND_WEAPON)
            {
                token = ParseConditionValue();
                StripComma(token);
                value = (uint32_t)BG_IndexForConditionValue(condition, token);
            }
            else
            {
                value = 1;
            }
            break;
        case ANIM_CONDTYPE_HASH:
            value = BG_StringHashValue(ParseConditionValue());
            break;
        case ANIM_CONDTYPE_WEAPON_ANIM:
            token = ParseConditionValue();
            StripComma(token);
            value = (uint32_t)BG_GetWeapAnimFromName(token + 1); // after the $
            break;
        case ANIM_CONDTYPE_INTEGER:
            token = ParseConditionValue();
            value = (uint32_t)std::atoi(token);
            if (!value && *token != '0')
                BG_AnimError("BG_ParseConditions: expected integer, found '%s'", token);
            break;
        }
        if (item->numConditions >= MAX_ANIMSCRIPT_CONDITIONS)
            BG_AnimError("BG_ParseConditions: exeeded max conditions for a scriptitem");
        animScriptCondition_t &entry = item->conditions[item->numConditions++];
        entry.index = condition;
        entry.value[0] = (int32_t)(uint32_t)value;
        entry.value[1] = (int32_t)(uint32_t)(value >> 32);
    }
    if (!item->numConditions)
        BG_AnimError("BG_ParseConditions: no conditions found");
}

// ---- commands ----

// jb_mp_s: 0x10216FD0. In the first pass it asks for the animation, in the second it looks it up.
static int32_t BG_AnimationIndexForString(const char *name)
{
    const uint32_t hash = BG_StringHashValue(name);
    if (!g_parse->loadAnims)
    {
        const animScriptData_t *const data = g_parse->data;
        for (int32_t i = 0; i < data->numAnimations; ++i)
        {
            if (data->animations[i].nameHash == hash && Is(name, data->animations[i].name))
                return i;
        }
        BG_AnimError("BG_AnimationIndexForString: unknown player animation '%s'", name);
    }

    uint32_t &count = *g_parse->loadAnimCount;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (g_parse->loadAnims[i].nameHash == hash && Is(name, g_parse->loadAnims[i].name))
            return (int32_t)i;
    }
    // SUQOS: DEVIATION - the DLL has no check here and would write past the array
    if (count >= (uint32_t)MAX_PLAYER_ANIMATIONS)
        BG_AnimError("BG_AnimationIndexForString: too many player animations at '%s'", name);
    loadAnim_t &anim = g_parse->loadAnims[count];
    anim.nameHash = hash;
    snprintf(anim.name, sizeof(anim.name), "%s", name);
    bg_animHooks.findAnim(ANIM_TREE, anim.name, &anim.animIndex, bgs->anim_user);
    return (int32_t)count++;
}

static uint32_t BG_GetStrafeFlags(const animScriptItem_t *item)
{
    static constexpr uint32_t strafeFlags[] = { 0, ANIMFL_STRAFE_RIGHT, ANIMFL_STRAFE_RIGHT | ANIMFL_STRAFE_FORE,
        ANIMFL_STRAFE_FORE, ANIMFL_STRAFE_LEFT | ANIMFL_STRAFE_FORE, ANIMFL_STRAFE_LEFT,
        ANIMFL_STRAFE_LEFT | ANIMFL_STRAFE_BACK, ANIMFL_STRAFE_BACK, ANIMFL_STRAFE_RIGHT | ANIMFL_STRAFE_BACK };
    for (int32_t i = 0; i < item->numConditions; ++i)
    {
        if (item->conditions[i].index == ANIM_COND_STRAFING)
            return strafeFlags[item->conditions[i].value[0]];
    }
    return 0;
}

// jb_mp_s: 0x102173B0
static void BG_InitAnimData(animScriptCommand_t *command, int32_t part, const char *name, const animScriptItem_t *item)
{
    const int32_t animIndex = BG_AnimationIndexForString(name);
    animation_t *const anim = &g_parse->data->animations[animIndex];
    command->animIndex[part] = (int16_t)animIndex;
    command->animDuration[part] = (int16_t)anim->duration;
    if (g_parse->loadAnims)
        return;

    const int32_t movetype = g_parse->movetype;
    if (movetype && command->bodyPart[part] != ANIM_BP_TORSO)
    {
        anim->movetype |= 1ull << movetype;
        if (movetype >= ANIM_MT_CLIMB_ROOT && movetype <= ANIM_MT_CLIMB_GET_OFF_BOTTOM)
            anim->flags |= ANIMFL_LADDER;
        anim->flags |= BG_GetStrafeFlags(item);
    }
    switch (g_parse->event)
    {
    case ANIM_ET_SCRIPTEVENT:
    case ANIM_ET_RELOAD:
        anim->moveSpeed = 0.0f;
        break;
    case ANIM_ET_FIREWEAPON:
        anim->flags |= ANIMFL_FIRE;
        anim->initialLerp = 30;
        break;
    case ANIM_ET_DEATH:
        anim->moveSpeed = 0.0f;
        anim->flags |= ANIMFL_DEATH;
        break;
    default:
        break;
    }
}

static void BG_InitWeaponAnim(void *asset, void *data)
{
    const WeaponDef *const weapDef = (const WeaponDef *)asset;
    const char *const name = weapDef->szXAnims[*(const int32_t *)data];
    // A weapon that is animated as another one is not looked at
    if ((weapDef->szPlayerAnimWeaponName && *weapDef->szPlayerAnimWeaponName) || !name || !*name)
        return;
    BG_AddWeaponString(weapDef->szInternalName);
    const int32_t animIndex = BG_AnimationIndexForString(name);
    if (g_parse->loadAnims)
        return;
    animation_t *const anim = &g_parse->data->animations[animIndex];
    if (g_parse->event == ANIM_ET_FIREWEAPON)
    {
        anim->flags |= ANIMFL_FIRE;
        anim->initialLerp = 30;
    }
    else if (g_parse->event == ANIM_ET_RELOAD)
    {
        anim->moveSpeed = 0.0f;
    }
}

// $name: an animation of the weapon in hand. jb_mp_s: 0x10217A40
static void BG_InitWeaponAnimData(animScriptCommand_t *command, int32_t part, const char *name)
{
    int32_t weapAnim = BG_GetWeapAnimFromName(name);
    command->animIndex[part] = (int16_t)-weapAnim;
    DB_EnumXAssets(ASSET_TYPE_WEAPON, BG_InitWeaponAnim, &weapAnim, false);
}

// What follows the name of an animation.
static void BG_ParseAnimOptions(animScriptCommand_t *command, int32_t part)
{
    animation_t *const anim = g_parse->loadAnims || command->animIndex[part] < 0
        ? nullptr : &g_parse->data->animations[command->animIndex[part]];
    while (const char *token = ParseToken(false))
    {
        if (Is(token, "duration"))
        {
            token = ParseToken(false);
            if (!token || !*token)
                BG_AnimError("BG_ParseCommands: expected duration value");
            command->animDuration[part] = (int16_t)std::atoi(token);
        }
        else if (Is(token, "turretanim"))
        {
            if (anim)
                anim->flags |= ANIMFL_TURRET;
            if (command->bodyPart[part] != ANIM_BP_BOTH)
                BG_AnimError("BG_ParseCommands: Turret animations can only be played on the 'both' body part");
        }
        else if (Is(token, "blendtime"))
        {
            token = ParseToken(false);
            if (!token || !*token)
                BG_AnimError("BG_ParseCommands: expected blendtime value");
            if (anim)
                anim->initialLerp = std::atoi(token);
        }
        else
        {
            UngetToken();
            break;
        }
    }
}

static void BG_ParseCommandSound(animScriptCommand_t *command)
{
    while (const char *token = ParseToken(false))
    {
        if (!Is(token, "sound"))
            BG_AnimError("BG_ParseCommands: unknown parameter '%s'", token);
        token = ParseToken(false);
        if (!token || !*token)
            BG_AnimError("BG_ParseCommands: expected sound");
        if (std::strstr(token, ".wav"))
            BG_AnimError("BG_ParseCommands: wav files not supported, only sound scripts");
        command->soundAlias = g_parse->data->soundAlias ? g_parse->data->soundAlias(token) : 0;
    }
}

// Up to the closing brace, which is left for the caller. jb_mp_s: 0x10218440
static void BG_ParseCommands(animScriptItem_t *item)
{
    for (;;)
    {
        const char *token = ParseToken(true);
        if (!token || !*token)
            return;
        if (Is(token, "}"))
        {
            UngetToken();
            return;
        }
        if (item->numCommands >= MAX_ANIMSCRIPT_COMMANDS)
            BG_AnimError("BG_ParseCommands: exceeded maximum number of animations (%i)", MAX_ANIMSCRIPT_COMMANDS);
        animScriptCommand_t *const command = &item->commands[item->numCommands++];
        *command = {};
        for (int32_t part = 0; token && part < 2; ++part)
        {
            const int32_t bodyPart = BG_IndexForString(token, animBodyPartsStr, true);
            command->bodyPart[part] = (int16_t)bodyPart;
            if (bodyPart <= 0)
            {
                BackUpToken();
                break;
            }
            token = ParseToken(false);
            if (!token || !*token)
                BG_AnimError("BG_ParseCommands: expected animation");
            command->animIndex[part] = -1;
            command->animDuration[part] = 0;
            char name[64];
            snprintf(name, sizeof(name), "%s", token);
            if (*name == '$')
                BG_InitWeaponAnimData(command, part, name + 1);
            else
                BG_InitAnimData(command, part, name, item);
            BG_ParseAnimOptions(command, part);
            if (bodyPart == ANIM_BP_BOTH)
                break;
            if (part == 0)
                token = ParseToken(false);
        }
        BG_ParseCommandSound(command);
    }
}

// ---- the script ----

enum animParseMode_t : int32_t
{
    PARSEMODE_DEFINES = 0,
    PARSEMODE_ANIMATION = 1,
    PARSEMODE_CANNED_ANIMATIONS = 2,
    PARSEMODE_STATECHANGES = 3,
    PARSEMODE_SCRIPTEVENTS = 4,
};

// set <condition> <name> = <bits>
static void BG_ParseDefine()
{
    AnimParse *const p = g_parse;
    const char *token = ParseToken(false);
    if (!token || !*token)
        BG_AnimError("BG_AnimParseAnimScript: expected condition type string");
    const int32_t condition = BG_IndexForString(token, animConditionsStr, false);
    if (animConditionsTable[condition].type != ANIM_CONDTYPE_BITFLAGS)
        BG_AnimError("BG_AnimParseAnimScript: can not make a define of type '%s'", token);
    token = ParseToken(false);
    if (!token || !*token)
        BG_AnimError("BG_AnimParseAnimScript: expected condition define string");
    const int32_t length = (int32_t)std::strlen(token) + 1;
    if (p->defineTextSize + length >= DEFINE_BUFFER_SIZE)
        BG_AnimError("BG_CopyStringIntoBuffer: out of buffer space");
    if (p->defineCount[condition] >= MAX_DEFINES_PER_CONDITION)
        BG_AnimError("BG_AnimParseAnimScript: too many defines at '%s'", token);
    char *const name = p->defineText + p->defineTextSize;
    std::memcpy(name, token, length);
    p->defineTextSize += length;

    token = ParseToken(false);
    if (!token)
        BG_AnimError("BG_AnimParseAnimScript: expected '=', found end of line");
    if (!Is(token, "="))
        BG_AnimError("BG_AnimParseAnimScript: expected '=', found '%s'", token);
    const uint64_t bits = BG_ParseConditionBits(condition);
    p->defines[condition][p->defineCount[condition]++] = { name, bits };
}

static void ExpectBrace()
{
    const char *const token = ParseToken(true);
    if (!token || !Is(token, "{"))
        BG_AnimError("BG_AnimParseAnimScript: expected '{'");
}

// { conditions { commands } ... }. The opening brace is read already.
static void BG_ParseScriptItems(animScript_t *script)
{
    animScriptData_t *const data = g_parse->data;
    *script = {};
    for (;;)
    {
        const char *const token = ParseToken(true);
        if (!token)
            BG_AnimError("BG_AnimParseAnimScript: unexpected end of file: %s", SCRIPT_FILE);
        if (Is(token, "}"))
            return;
        if (Is(token, "{"))
            BG_AnimError("BG_AnimParseAnimScript: unexpected '%s'", token);
        BackUpToken(); // it is the first condition

        animScriptItem_t item = {};
        BG_ParseConditions(&item);
        if (script->numItems >= MAX_ANIMSCRIPT_ITEMS_PER_SCRIPT)
            BG_AnimError("BG_AnimParseAnimScript: exceeded maximum items per script (%i)",
                MAX_ANIMSCRIPT_ITEMS_PER_SCRIPT);
        if (data->numScriptItems >= MAX_ANIMSCRIPT_ITEMS)
            BG_AnimError("BG_AnimParseAnimScript: exceeded maximum global items (%i)", MAX_ANIMSCRIPT_ITEMS);
        animScriptItem_t *const stored = &data->scriptItems[data->numScriptItems++];
        *stored = item;
        script->items[script->numItems++] = stored;
        ExpectBrace();
        BG_ParseCommands(stored);
        const char *const end = ParseToken(true);
        if (!end || !Is(end, "}"))
            BG_AnimError("BG_AnimParseAnimScript: unexpected end of file: %s", SCRIPT_FILE);
    }
}

// state <name> { <movetype> { items } ... }
static void BG_ParseAnimationState()
{
    const char *token = ParseToken(false);
    if (!token)
        BG_AnimError("BG_AnimParseAnimScript: expected state type");
    const int32_t state = BG_IndexForString(token, animStateStr, false);
    ExpectBrace();
    for (;;)
    {
        token = ParseToken(true);
        if (!token)
            BG_AnimError("BG_AnimParseAnimScript: unexpected end of file: %s", SCRIPT_FILE);
        if (Is(token, "}"))
            return;
        const int32_t movetype = BG_IndexForString(token, animMoveTypesStr, false);
        g_parse->movetype = movetype;
        ExpectBrace();
        BG_ParseScriptItems(&g_parse->data->scriptAnims[state][movetype]);
    }
}

// What FOR_EACH_WEAPON made, while it is read.
static std::string s_weaponScript;

struct WeaponTemplate
{
    const char *text; // behind the opening brace
    int32_t weapAnim;
    int32_t line;
};

static void BG_AddWeaponScript(const WeaponDef *weapDef, const WeaponTemplate &source)
{
    AnimParse *const p = g_parse;
    // One that is animated as another weapon has no part of its own.
    if (weapDef->szPlayerAnimWeaponName && *weapDef->szPlayerAnimWeaponName)
        return;
    const char *const animName = weapDef->szXAnims[source.weapAnim];
    if (!animName || !*animName)
        return;
    p->text = source.text;
    p->line = source.line;
    int32_t depth = 1;
    while (depth > 0)
    {
        const size_t space = std::strspn(p->text, " \t\n\r");
        s_weaponScript.append(p->text, space);
        char *const token = ParseToken(true, true);
        if (!token || !*token)
            return;
        if (Is(token, "{"))
            ++depth;
        else if (Is(token, "}") && --depth == 0)
            return;
        const bool comma = StripComma(token);
        if (Is(token, "$name"))
        {
            s_weaponScript += weapDef->szInternalName;
        }
        else if (*token == '$')
        {
            if (BG_GetWeapAnimFromName(token + 1) != source.weapAnim)
                BG_AnimError("BG_ParseForEachWeapon: the only valid variables are $weapon and the animation specified in "
                             "FOR_EACH_WEAPON; '%s' is not allowed", token);
            s_weaponScript += animName;
        }
        else
        {
            s_weaponScript += token;
        }
        if (comma)
            s_weaponScript += ',';
    }
}

// FOR_EACH_WEAPON ( $animation ) { text }: reads the text once for each weapon that has the animation, with $name and
// $animation filled in. The stock script has it in comments only. jb_mp_s: 0x10217B70
static void BG_ParseForEachWeapon()
{
    AnimParse *const p = g_parse;
    const char *token = ParseToken(false);
    if (!token || !Is(token, "("))
        BG_AnimError("BG_ParseForEachWeapon: expected '('");
    token = ParseToken(false);
    if (!token || *token != '$')
        BG_AnimError("BG_ParseForEachWeapon: expected a weapAnimName beginning with '$'");
    WeaponTemplate source;
    source.weapAnim = BG_GetWeapAnimFromName(token + 1);
    token = ParseToken(false);
    if (!token || !Is(token, ")"))
        BG_AnimError("BG_ParseForEachWeapon: expected ')'");
    token = ParseToken(true, true);
    if (!token || !Is(token, "{"))
        BG_AnimError("BG_ParseForEachWeapon: expected '{'");
    source.text = p->text;
    source.line = p->line;

    s_weaponScript.clear();
    DB_EnumXAssets(
        ASSET_TYPE_WEAPON,
        [](void *asset, void *context) {
            BG_AddWeaponScript((const WeaponDef *)asset, *(const WeaponTemplate *)context);
        },
        &source, false);

    p->text = source.text;
    p->line = source.line;
    int32_t depth = 1;
    while (depth > 0 && (token = ParseToken(true, true)) != nullptr)
        depth += Is(token, "{") ? 1 : Is(token, "}") ? -1 : 0;
    if (s_weaponScript.empty())
        return;
    p->outerText = p->text;
    p->outerLine = p->line;
    p->text = s_weaponScript.c_str();
    p->line = 1;
}

// jb_mp_s: 0x10218AF0
static void BG_AnimParseAnimScript(animScriptData_t *data, loadAnim_t *loadAnims, uint32_t *loadAnimCount)
{
    const RawFile *const file = DB_FindXAsset<RawFile>(ASSET_TYPE_RAWFILE, SCRIPT_FILE);
    if (!file || !file->buffer)
        BG_Error("Couldn't load player animation script %s\n", SCRIPT_FILE);

    AnimParse *const p = (AnimParse *)std::calloc(1, sizeof(AnimParse));
    if (!p)
        BG_Error("Couldn't load player animation script %s\n", SCRIPT_FILE);
    g_parse = p;
    p->text = file->buffer;
    p->line = 1;
    p->data = data;
    p->loadAnims = loadAnims;
    p->loadAnimCount = loadAnimCount;
    p->event = -1;
    data->numScriptItems = 0;

    int32_t mode = PARSEMODE_DEFINES;
    while (const char *token = ParseToken(true))
    {
        const int32_t newMode = BG_IndexForString(token, animParseModesStr, true);
        if (newMode >= 0)
        {
            mode = newMode;
            p->movetype = 0;
            p->event = -1;
            continue;
        }
        switch (mode)
        {
        case PARSEMODE_DEFINES:
            // Other words are passed over, like in the DLL
            if (Is(token, "set"))
                BG_ParseDefine();
            break;
        case PARSEMODE_ANIMATION:
            if (!Is(token, "state"))
                BG_AnimError("BG_AnimParseAnimScript: expected 'state'");
            BG_ParseAnimationState();
            break;
        case PARSEMODE_SCRIPTEVENTS:
            p->event = BG_IndexForString(token, animEventTypesStr, false);
            ExpectBrace();
            BG_ParseScriptItems(&data->scriptEvents[p->event]);
            break;
        default:
            // The DLL has nowhere to put these two and crashes on them
            BG_AnimError("BG_AnimParseAnimScript: unexpected '%s'", token);
        }
    }
    g_parse = nullptr;
    std::free(p);
}

// jb_mp_s: 0x10217920
static const loadAnim_t *BG_FindLoadAnim(uint32_t animIndex)
{
    for (uint32_t i = 0; i < g_loadAnimCount; ++i)
    {
        if (g_loadAnims[i].animIndex == animIndex)
            return &g_loadAnims[i];
    }
    return nullptr;
}

static void BG_SetAnimName(animation_t *anim, const char *name)
{
    snprintf(anim->name, sizeof(anim->name), "%s", name);
    anim->nameHash = BG_StringHashValue(name);
}

// jb_mp_s: 0x10219490, first half
static void BG_SetupAnimations(animScriptData_t *data, uint32_t animCount)
{
    if (animCount > (uint32_t)MAX_PLAYER_ANIMATIONS)
        BG_Error("Player animation index %i out of 0 to %i range", animCount, MAX_PLAYER_ANIMATIONS);
    data->numAnimations = (int32_t)animCount;
    snprintf(data->animations[0].name, sizeof(data->animations[0].name), "root");
    data->animations[0].nameHash = 0;
    data->animations[0].flags |= ANIMFL_UNUSED | ANIMFL_NO_BLEND;
    for (uint32_t i = 1; i < animCount; ++i)
    {
        animation_t *const anim = &data->animations[i];
        const loadAnim_t *const loadAnim = BG_FindLoadAnim(i);
        if (!loadAnim)
        {
            snprintf(anim->name, sizeof(anim->name), "unused");
            anim->nameHash = 0;
            anim->flags |= ANIMFL_UNUSED;
            continue;
        }
        BGAnimInfo info = {};
        bg_animHooks.getAnimInfo(data->animTree, i, &info);
        if (!anim->initialLerp)
            anim->initialLerp = -1;
        if (info.isNode)
        {
            BG_SetAnimName(anim, loadAnim->name);
            anim->flags |= ANIMFL_NO_BLEND;
            anim->moveSpeed = 0.0f;
            anim->duration = 0;
        }
        else
        {
            BG_SetAnimName(anim, info.name);
            anim->moveSpeed = info.length == 0.0f ? 0.0f : info.moveDist / info.length;
            anim->duration = info.length == 0.0f ? 500 : (int32_t)(info.length * 1000.0);
            if (anim->duration < 500)
                anim->duration = 500;
        }
        if (info.isLooped)
            anim->flags |= ANIMFL_LOOPING;
    }
}

// The animations of reloads get their notetracks. jb_mp_s: 0x10219490, second half
static void BG_SetupAnimNoteTypes(animScriptData_t *data)
{
    for (int32_t i = 0; i < data->numAnimations; ++i)
        data->animations[i].noteType = 0;
    if (bgs->anim_user)
        return;
    const animScript_t &script = data->scriptEvents[ANIM_ET_RELOAD];
    for (int32_t i = 0; i < script.numItems; ++i)
    {
        const animScriptItem_t *const item = script.items[i];
        for (int32_t command = 0; command < item->numCommands; ++command)
        {
            for (int32_t part = 0; part < 2; ++part)
            {
                // SUQOS: DEVIATION - the DLL also writes before the array for an animation of the weapon in hand
                const int32_t animIndex = item->commands[command].animIndex[part];
                if (item->commands[command].bodyPart[part] && animIndex >= 0)
                    data->animations[animIndex].noteType = 1;
            }
        }
    }
}

// jb_mp_s: 0x102196D0, 0x10219490
void BG_LoadPlayerAnims()
{
    if (!bg_animHooks.findAnim || !bg_animHooks.loadTree || !bg_animHooks.getAnimInfo)
        BG_Error("BG_LoadPlayerAnims: BG_SetAnimHooks was not called\n");
    std::memset(g_weaponStrings, 0, sizeof(g_weaponStrings));
    g_weaponStringCount = 0;
    std::memset(g_loadAnims, 0, sizeof(g_loadAnims));
    g_loadAnimCount = 0;

    animScriptData_t *const data = &bgs->animScriptData;
    BG_AnimParseAnimScript(data, g_loadAnims, &g_loadAnimCount);
    bg_animHooks.findAnim(ANIM_TREE, "torso", &bgs->generic_human.torso, bgs->anim_user);
    bg_animHooks.findAnim(ANIM_TREE, "legs", &bgs->generic_human.legs, bgs->anim_user);
    bg_animHooks.findAnim(ANIM_TREE, "turning", &bgs->generic_human.turning, bgs->anim_user);

    uint32_t animCount = 0;
    bgs->generic_human.anims = bg_animHooks.loadTree(ANIM_TREE, bgs->anim_user, &animCount);
    if (!bgs->generic_human.anims)
        BG_Error("Could not find animation tree '%s'", ANIM_TREE);
    data->animTree = bgs->generic_human.anims;
    data->torsoAnim = (uint16_t)bgs->generic_human.torso;
    data->legsAnim = (uint16_t)bgs->generic_human.legs;
    data->turningAnim = (uint16_t)bgs->generic_human.turning;
    BG_SetupAnimations(data, animCount);
    BG_AnimParseAnimScript(data, nullptr, nullptr);
    BG_SetupAnimNoteTypes(data);
}

// ---- picking an animation ----

static void BG_SetConditionBit(clientInfo_t *ci, int32_t condition, int32_t value)
{
    ci->clientConditions[condition] = 1ull << value;
}

// jb_mp_s: 0x10214330
void BG_SetWeaponConditions(int32_t clientNum, const WeaponDef *weapDef)
{
    clientInfo_t *const ci = &bgs->clientinfo[clientNum];
    const char *const name = weapDef->szPlayerAnimWeaponName && *weapDef->szPlayerAnimWeaponName
        ? weapDef->szPlayerAnimWeaponName : weapDef->szInternalName;
    ci->clientConditions[ANIM_COND_WEAPON] = (uint64_t)(int64_t)BG_FindWeaponString(name);
    BG_SetConditionBit(ci, ANIM_COND_PLAYERANIMTYPE, weapDef->playerAnimType);
    BG_SetConditionBit(ci, ANIM_COND_WEAPONCLASS, weapDef->weapClass);
}

// The weapon that the conditions are set for. jb_mp_s: 0x10215A40
static const WeaponDef *BG_GetConditionWeapon(const clientInfo_t *ci)
{
    const uint32_t index = (uint32_t)ci->clientConditions[ANIM_COND_WEAPON];
    if (index >= (uint32_t)g_weaponStringCount)
        return nullptr;
    const int32_t weapon = BG_GetWeaponIndexForName(g_weaponStrings[index], nullptr);
    return weapon ? BG_GetWeaponDef(weapon) : nullptr;
}

// jb_mp_s: 0x10215AC0
static bool BG_EvaluateConditions(const clientInfo_t *ci, const animScriptItem_t *item)
{
    for (int32_t i = 0; i < item->numConditions; ++i)
    {
        const animScriptCondition_t &condition = item->conditions[i];
        const uint64_t actual = ci->clientConditions[condition.index];
        if (animConditionsTable[condition.index].type == ANIM_CONDTYPE_BITFLAGS)
        {
            const uint64_t wanted = (uint32_t)condition.value[0] | ((uint64_t)(uint32_t)condition.value[1] << 32);
            if (!(actual & wanted))
                return false;
        }
        else if (animConditionsTable[condition.index].type == ANIM_CONDTYPE_WEAPON_ANIM)
        {
            const WeaponDef *const weapDef = BG_GetConditionWeapon(ci);
            if (!weapDef || !weapDef->szXAnims[condition.value[0]] || !*weapDef->szXAnims[condition.value[0]])
                return false;
        }
        else if ((uint32_t)actual != (uint32_t)condition.value[0])
        {
            return false;
        }
    }
    return true;
}

// jb_mp_s: 0x10215B60. bodyPart 0: any
static const animScriptItem_t *BG_FirstValidItem(const clientInfo_t *ci, const animScript_t *script, int32_t bodyPart)
{
    for (int32_t i = 0; i < script->numItems; ++i)
    {
        const animScriptItem_t *const item = script->items[i];
        bool hasPart = !bodyPart;
        for (int32_t command = 0; command < item->numCommands; ++command)
            hasPart |= ((item->commands[command].bodyPart[0] | item->commands[command].bodyPart[1]) & bodyPart) != 0;
        if (hasPart && BG_EvaluateConditions(ci, item))
            return item;
    }
    return nullptr;
}

// An animation of the weapon in hand, as its number in the tree. -1: there is none.
static int32_t BG_GetWeaponAnimIndex(const playerState_t *ps, int32_t weapAnim)
{
    const animScriptData_t &data = bgs->animScriptData;
    const WeaponDef *const weapDef = BG_GetConditionWeapon(BG_ClientInfo(ps));
    if (!weapDef || !weapDef->szXAnims[weapAnim])
        return -1;
    const char *const name = weapDef->szXAnims[weapAnim];
    const int32_t current = ps->torsoAnim & ~ANIM_TOGGLE_BIT;
    if (current >= data.numAnimations)
        BG_Error("BG_GetAnimString: anim index is out of range");
    if (Is(name, data.animations[current].name))
        return current;
    const uint32_t hash = BG_StringHashValue(name);
    for (int32_t i = 0; i < data.numAnimations; ++i)
    {
        if (data.animations[i].nameHash == hash && Is(name, data.animations[i].name))
            return i;
    }
    BG_Error("BG_AnimationIndexForString: unknown player animation '%s'", name);
}

// jb_mp_s: 0x10217190. Returns the time of the animation when it was started on the legs, else -1.
int32_t BG_PlayAnim(playerState_t *ps, int32_t animNum, animBodyPart_t bodyPart, int32_t forceDuration, bool setTimer,
    bool isContinue, bool force)
{
    if (animNum < 0)
    {
        animNum = BG_GetWeaponAnimIndex(ps, -animNum);
        if (animNum < 0)
            return -1;
    }
    animation_t *const anim = &bgs->animScriptData.animations[animNum];
    const int32_t forcedAnimDuration = BG_ClientInfo(ps)->forcedAnimDuration;
    int32_t duration;
    if (forcedAnimDuration && bodyPart == ANIM_BP_TORSO)
    {
        // Played faster or slower to fit
        anim->flags |= ANIMFL_FORCED_SPEED;
        anim->moveSpeed = (float)(anim->duration + EXTRA_ANIM_TIME) / (float)forcedAnimDuration;
        duration = forcedAnimDuration + EXTRA_ANIM_TIME;
    }
    else
    {
        duration = (forceDuration ? forceDuration : anim->duration) + EXTRA_ANIM_TIME;
    }
    if (bodyPart != ANIM_BP_LEGS && bodyPart != ANIM_BP_TORSO && bodyPart != ANIM_BP_BOTH)
        return -1;

    bool wasSet = false;
    if (bodyPart != ANIM_BP_TORSO && (ps->legsTimer <= EXTRA_ANIM_TIME || force))
    {
        if (!isContinue || (ps->legsAnim & ~ANIM_TOGGLE_BIT) != animNum)
        {
            wasSet = true;
            ps->legsAnimDuration = duration;
            ps->legsAnim = animNum | (~ps->legsAnim & ANIM_TOGGLE_BIT);
            if (setTimer)
                ps->legsTimer = duration;
        }
        else if (setTimer && (anim->flags & ANIMFL_LOOPING) != 0)
        {
            ps->legsTimer = duration;
        }
    }
    if (bodyPart == ANIM_BP_LEGS)
        return wasSet ? duration : -1;

    // An animation for both is on the legs; the torso has none
    const int32_t torsoAnim = bodyPart == ANIM_BP_BOTH ? 0 : animNum;
    const animation_t &torsoAnimation = bgs->animScriptData.animations[torsoAnim];
    if (ps->torsoTimer <= EXTRA_ANIM_TIME || force)
    {
        if (!isContinue || (ps->torsoAnim & ~ANIM_TOGGLE_BIT) != torsoAnim)
        {
            ps->torsoAnimDuration = duration;
            const int32_t toggle = isContinue ? ps->torsoAnim : ~ps->torsoAnim;
            ps->torsoAnim = torsoAnim | (toggle & ANIM_TOGGLE_BIT);
            if (setTimer)
                ps->torsoTimer = duration;
            return duration;
        }
        if (setTimer && (torsoAnimation.flags & ANIMFL_LOOPING) != 0)
            ps->torsoTimer = duration;
    }
    return wasSet ? duration : -1;
}

// jb_mp_s: 0x102175D0. The time of the leg animation, else that of the torso, else 0.
static int32_t BG_ExecuteCommand(playerState_t *ps, const animScriptCommand_t *command, bool setTimer, bool isContinue,
    bool force)
{
    int32_t legsDuration = -1;
    int32_t torsoDuration = -1;
    for (int32_t part = 0; part < 2; ++part)
    {
        const animBodyPart_t bodyPart = (animBodyPart_t)command->bodyPart[part];
        if (bodyPart == ANIM_BP_UNUSED)
            continue;
        const int32_t duration = BG_PlayAnim(ps, command->animIndex[part], bodyPart, command->animDuration[part],
            setTimer, isContinue, force);
        if (bodyPart == ANIM_BP_LEGS || bodyPart == ANIM_BP_BOTH)
            legsDuration = duration;
        else
            torsoDuration = duration;
    }
    if (command->soundAlias && bgs->animScriptData.playSoundAlias)
        bgs->animScriptData.playSoundAlias(ps->clientNum, command->soundAlias);
    if (legsDuration > 0)
        return legsDuration;
    return torsoDuration > 0 ? torsoDuration : 0;
}

// jb_mp_s: 0x102176D0
int32_t BG_AnimScriptEvent(playerState_t *ps, scriptAnimEventTypes_t event, bool isContinue, bool force)
{
    clientInfo_t *const ci = BG_ClientInfo(ps);
    // Counts for this event only
    const int32_t forcedAnimDuration = ci->forcedAnimDuration;
    ci->forcedAnimDuration = 0;
    if (event != ANIM_ET_DEATH && ps->pm_type >= PM_DEAD)
        return -1;
    if ((ps->pm_flags & PMF_TRAVERSING) != 0 && event != ANIM_ET_FIREWEAPON)
        return -1;
    const animScriptItem_t *const item = BG_FirstValidItem(ci, &bgs->animScriptData.scriptEvents[event], 0);
    if (!item || !item->numCommands)
        return -1;
    const animScriptCommand_t *const command = &item->commands[std::rand() % item->numCommands];
    ci->forcedAnimDuration = forcedAnimDuration;
    const int32_t duration = BG_ExecuteCommand(ps, command, true, isContinue, force);
    ci->forcedAnimDuration = 0;
    return duration;
}

// jb_mp_s: 0x102177D0
int32_t BG_AnimScriptAnimation(playerState_t *ps, scriptAnimMoveTypes_t movetype, animBodyPart_t bodyPart)
{
    if (ps->pm_type >= PM_DEAD)
        return -1;
    if ((ps->coverState.flags & COVER_IN_COVER) != 0 && (ps->coverState.flags & COVER_MODE_EXIT_COVER) == 0)
        return -1;
    clientInfo_t *const ci = BG_ClientInfo(ps);
    const animScriptItem_t *const item =
        BG_FirstValidItem(ci, &bgs->animScriptData.scriptAnims[AISTATE_COMBAT][movetype], bodyPart);
    if (!item || !item->numCommands)
        return -1;
    BG_SetConditionBit(ci, ANIM_COND_MOVETYPE,
        (ps->pm_flags & PMF_SPRINTING) != 0 ? (int32_t)ANIM_MT_SPRINT : (int32_t)movetype);
    return BG_ExecuteCommand(ps, &item->commands[ps->clientNum % item->numCommands], false, true, false);
}

// jb_mp_s: 0x10215BF0
const char *BG_GetScriptAnimName(scriptAnimMoveTypes_t movetype, int32_t clientNum)
{
    constexpr int32_t wholeBody = ANIM_BP_LEGS | ANIM_BP_TORSO;
    const animScriptData_t &data = bgs->animScriptData;
    const animScriptItem_t *const item =
        BG_FirstValidItem(&bgs->clientinfo[clientNum], &data.scriptAnims[AISTATE_COMBAT][movetype], wholeBody);
    if (!item || item->numCommands <= 0)
        return nullptr;
    const animScriptCommand_t &command = item->commands[clientNum % item->numCommands];
    for (int32_t i = 0; i < 2; ++i)
    {
        // Below 0: an animation of the weapon, which the DLL does not expect here
        if (command.bodyPart[i] == wholeBody)
            return command.animIndex[i] >= 0 ? data.animations[command.animIndex[i]].name : nullptr;
    }
    return nullptr;
}

// jb_mp_s: 0x102151A0
void BG_AnimUpdatePlayerStateConditions(pmove_t *pm)
{
    const playerState_t *const ps = pm->ps;
    uint64_t *const conditions = BG_ClientInfo(ps)->clientConditions;
    if (ps->scriptedAnim)
        conditions[ANIM_COND_EVENT] = (uint32_t)ps->scriptedAnim;
    conditions[ANIM_COND_WEAPON_POSITION] =
        (ps->eFlags & EF_AIM_DOWN_SIGHT) != 0 || (ps->pm_flags & PMF_SIGHT_AIMING) != 0;
    conditions[ANIM_COND_MOUNTED] = (ps->eFlags & EF_TURRET_ACTIVE) != 0;
    conditions[ANIM_COND_UNDERHAND] = ps->viewangles[PITCH] > 0.0f;
    conditions[ANIM_COND_FIRING] = (pm->cmd.buttons & BUTTON_ATTACK) != 0;
    conditions[ANIM_COND_PLAYER] = 1;
    if ((ps->pm_flags & PMF_TRAVERSING) != 0)
        conditions[ANIM_COND_TRAVERSAL] = (uint32_t)ps->travState.type;
    if ((ps->pm_flags & PMF_SPRINTING) != 0)
        conditions[ANIM_COND_MOVETYPE] = 1ull << ANIM_MT_SPRINT;
    if (!ps->weapon)
        return;
    const WeaponDef *const weapDef = BG_GetWeaponDef(BG_GetViewmodelWeaponIndex(ps));
    BG_SetWeaponConditions(ps->clientNum, weapDef);
    const int32_t ammo = ps->ammoclip[weapDef->iClipIndex];
    conditions[ANIM_COND_AMMO_CLIP] = (uint32_t)ammo;
    conditions[ANIM_COND_WEAPON_AMMO] = !ammo ? 0 : (ammo == weapDef->iClipSize ? 2 : 1);
}

} // namespace qos
