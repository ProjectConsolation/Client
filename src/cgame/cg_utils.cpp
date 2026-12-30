#include "cg_local.h"
#include "cg_math.h"
#include "cg_text.h"

#include "database/zone/zone_registry.h"
#include "xanim/dobj_management.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace qos
{

using namespace bg_math;

cg_t cg;
cgs_t cgs;
cgMedia_t cgMedia;
cgSounds_t cgSounds;
centity_t cg_entities[MAX_GENTITIES];
weaponInfo_t cg_weaponsArray[MAX_WEAPONS];
cgameImport_t cgi;

CgBgsScope::CgBgsScope()
{
    bgs = &cg.bgs;
}

CgBgsScope::~CgBgsScope()
{
    bgs = nullptr;
}

void CG_SetImports(const cgameImport_t &imports)
{
    static_assert(sizeof(cgameImport_t) % sizeof(void *) == 0);
    void *functions[sizeof(cgameImport_t) / sizeof(void *)];
    std::memcpy(functions, &imports, sizeof(imports));
    for (size_t i = 0; i < sizeof(functions) / sizeof(functions[0]); ++i)
    {
        if (functions[i])
            continue;
        char text[64];
        std::snprintf(text, sizeof(text), "CG_SetImports: function %u is missing\n", (uint32_t)i);
        if (imports.error)
            imports.error(text);
        std::abort();
    }
    cgi = imports;
}

// Four texts can be in use at a time.
const char *CG_va(const char *format, ...)
{
    static char buffers[4][1024];
    static int32_t next;
    char *text = buffers[next++ & 3];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(buffers[0]), format, args);
    va_end(args);
    return text;
}

#define CG_FORMAT_TEXT(text, format) \
    char text[4096]; \
    va_list args; \
    va_start(args, format); \
    std::vsnprintf(text, sizeof(text), format, args); \
    va_end(args)

void CG_Printf(int32_t channel, const char *format, ...)
{
    CG_FORMAT_TEXT(text, format);
    cgi.print(channel, text);
}

void CG_PrintWarning(int32_t channel, const char *format, ...)
{
    CG_FORMAT_TEXT(text, format);
    cgi.printWarning(channel, text);
}

void CG_PrintError(int32_t channel, const char *format, ...)
{
    CG_FORMAT_TEXT(text, format);
    cgi.printError(channel, text);
}

void CG_Error(const char *format, ...)
{
    CG_FORMAT_TEXT(text, format);
    cgi.error(text);
    std::abort();
}

static int32_t cg_unportedCount;

void CG_Unported(const char *name, uint32_t address)
{
    static uint32_t reported[128];
    for (int32_t i = 0; i < cg_unportedCount; ++i)
    {
        if (reported[i] == address)
            return;
    }
    if (cg_unportedCount < 128)
        reported[cg_unportedCount++] = address;
    CG_PrintError(CON_CHANNEL_CLIENT, "SUQOS: %s (0x%X) is not written yet\n", name, address);
}

int32_t CG_GetUnportedCount()
{
    return cg_unportedCount;
}

const char *CG_ConfigString(int32_t index)
{
    return cgi.getConfigString(index);
}

int32_t CG_ConfigStringInt(int32_t index)
{
    return std::atoi(cgi.getConfigString(index));
}

const char *CG_Argv(int32_t index)
{
    return index < cgi.commandArgc() ? cgi.commandArgv(index) : "";
}

int32_t CG_ArgvInt(int32_t index)
{
    return std::atoi(CG_Argv(index));
}

float CG_ArgvFloat(int32_t index)
{
    return (float)std::atof(CG_Argv(index));
}

float CG_Random()
{
    return (float)std::rand() * 0.000030517578125f;
}

Material *CG_RegisterMaterial(const char *name)
{
    return DB_FindXAsset<Material>(ASSET_TYPE_MATERIAL, name[0] ? name : "$default");
}

DObj_s *CG_GetClientDObj(int32_t handle)
{
    return Com_GetClientDObj(handle, cg.localClientNum);
}

clientInfo_t *CG_GetEntityClientInfo(const centity_t *cent)
{
    if (cent->nextState.eType == ET_PLAYER_CORPSE)
        return &cgs.corpseinfo[cent->nextState.number - com_playerSlots];
    return &cg.bgs.clientinfo[cent->nextState.clientNum];
}

int32_t CG_GetViewmodelWeapon(const playerState_t *ps)
{
    return ps->weapFlags & PWF_USING_OFFHAND ? ps->offHandIndex : ps->weapon;
}

// ---- tokens ----

static const char *SkipSpaces(const char *text, bool allowLineBreaks, bool *newLine)
{
    while (true)
    {
        while (*text && (uint8_t)*text <= ' ')
        {
            if (*text == '\n')
            {
                *newLine = true;
                if (!allowLineBreaks)
                    return text;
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
            text += 2;
            while (*text && !(text[0] == '*' && text[1] == '/'))
                ++text;
            if (*text)
                text += 2;
        }
        else
        {
            return text;
        }
    }
}

static const char *ParseToken(const char **textPointer, bool allowLineBreaks)
{
    static char token[MAX_TOKEN_SIZE];
    token[0] = 0;
    const char *text = *textPointer;
    if (!text)
        return token;
    bool newLine = false;
    text = SkipSpaces(text, allowLineBreaks, &newLine);
    if (!*text || (newLine && !allowLineBreaks))
    {
        *textPointer = text;
        return token;
    }
    int32_t length = 0;
    const bool quoted = *text == '"';
    if (quoted)
        ++text;
    while (*text && (quoted ? *text != '"' : (uint8_t)*text > ' '))
    {
        if (length < MAX_TOKEN_SIZE - 1)
            token[length++] = *text;
        ++text;
    }
    if (quoted && *text)
        ++text;
    token[length] = 0;
    *textPointer = text;
    return token;
}

const char *CG_ParseToken(const char **text)
{
    return ParseToken(text, true);
}

const char *CG_ParseTokenOnLine(const char **text)
{
    return ParseToken(text, false);
}

void CG_SkipRestOfLine(const char **text)
{
    while (**text && **text != '\n')
        ++*text;
    if (**text)
        ++*text;
}

} // namespace qos
