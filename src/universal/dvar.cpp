#include <universal/q_shared.h>
#include <qcommon/qcommon.h>
#include <qcommon/threads.h>

#include <Windows.h>
#include <win32/win_local.h>
#include <qcommon/com_playerprofile.h>
#include <universal/assertive.h>
#include <universal/com_math.h>
#include <universal/com_memory.h>
#include <universal/q_parse.h>

#include <algorithm>
#include <cfloat>
#include <climits>
#include <initializer_list>
#include <mutex>
#include <string>
#include <vector>

// The dvars of jb_mp_s.dll. All of them, with defaults, limits and flags: docs/DVARS.md.

// SUQOS: DEVIATION - 3000 in the DLL (0xBB8 at 0x102769CD). The mods' dvars come on top of the game's.
static constexpr int DVAR_MAX = 4096;
static constexpr int DVAR_HASH_SIZE = 256;
static constexpr int DVAR_INVALID_ENUM_INDEX = -1337;
static constexpr int DVAR_MAX_STRING = 1024;

int32_t dvar_modifiedFlags; // jb_mp_s: 0x1149E6BC

static dvar_s s_dvarPool[DVAR_MAX];                 // 0x114A00E0
static dvar_s *s_dvarHashTable[DVAR_HASH_SIZE];     // 0x1149FCE0
static dvar_s *s_sortedDvars[DVAR_MAX];             // 0x1149FCD4, a list through dvar_s::next in the DLL
int dvarCount;                                      // 0x1149FCC8

// The second flag word, dvar_s + 0x0A in the DLL (Dvar_AddConfigFlags).
static uint16_t s_dvarConfigFlags[DVAR_MAX];

static bool s_isLoadingAutoExec;                    // 0x1149FCCC
static const dvar_s *dvar_cheats;                   // 0x1149FCD8

// The DLL's critical section 4 (0x114DAB98). It is recursive there too.
static std::recursive_mutex s_dvarLock;
using DvarLock = std::lock_guard<std::recursive_mutex>;

static void Dvar_SetVariantLocked(dvar_s *dvar, DvarValue value, DvarSetSource source);

static bool Dvar_AreCheatsOff()
{
    return dvar_cheats && !dvar_cheats->current.enabled;
}

// jb_mp_s: 0x10275260
static int generateHashValue(const char *fname)
{
    if (!fname)
        Com_Error(ERR_DROP, "\x15" "null name in generateHashValue");
    uint8_t hash = 0;
    for (int i = 0; fname[i]; ++i)
        hash += (uint8_t)(tolower((uint8_t)fname[i]) * (i + 119));
    return hash;
}

static bool CompareDvars(const dvar_t *cached0, const dvar_t *cached1)
{
    return I_stricmp(cached0->name, cached1->name) < 0;
}

// The DLL walks its list without a lock. The array moves when a dvar is added, so this takes a copy.
static std::vector<const dvar_s *> Dvar_CopySorted()
{
    DvarLock lock(s_dvarLock);
    return std::vector<const dvar_s *>(s_sortedDvars, s_sortedDvars + dvarCount);
}

void __cdecl Dvar_ForEach(void(__cdecl *callback)(const dvar_s *, void *), void *userData)
{
    for (const dvar_s *dvar : Dvar_CopySorted())
        callback(dvar, userData);
}

// jb_mp_s: 0x102752D0
void __cdecl Dvar_SetInAutoExec(bool inAutoExec)
{
    s_isLoadingAutoExec = inAutoExec;
}

// jb_mp_s: 0x10275220
char __cdecl Dvar_IsValidName(const char *dvarName)
{
    if (!dvarName)
        return 0;
    for (; *dvarName; ++dvarName)
    {
        if (!isalnum((uint8_t)*dvarName) && *dvarName != '_')
            return 0;
    }
    return 1;
}

// jb_mp_s: 0x10275F90
const char *__cdecl Dvar_IndexStringToEnumString(const dvar_s *dvar, const char *indexString)
{
    iassert(dvar);
    iassert(indexString);
    vassert(dvar->type == DVAR_TYPE_ENUM, "(dvar->name) = %s", dvar->name);
    if (!dvar->domain.enumeration.stringCount)
        return "";
    for (const char *digit = indexString; *digit; ++digit)
    {
        if (!isdigit((uint8_t)*digit))
            return "";
    }
    // SUQOS: DEVIATION - the DLL reads past the list when the number is too high.
    const int enumIndex = atoi(indexString);
    if (enumIndex < 0 || enumIndex >= dvar->domain.enumeration.stringCount)
        return "";
    return dvar->domain.enumeration.strings[enumIndex];
}

// jb_mp_s: 0x10274F80
const char *__cdecl Dvar_ValueToString(const dvar_s *dvar, DvarValue value)
{
    switch (dvar->type)
    {
    case DVAR_TYPE_BOOL:
        return value.enabled ? "1" : "0";
    case DVAR_TYPE_FLOAT:
        return va("%g", value.value);
    case DVAR_TYPE_FLOAT_2:
        return va("%g %g", value.vector[0], value.vector[1]);
    case DVAR_TYPE_FLOAT_3:
        return va("%g %g %g", value.vector[0], value.vector[1], value.vector[2]);
    case DVAR_TYPE_FLOAT_4:
        return va("%g %g %g %g", value.vector[0], value.vector[1], value.vector[2], value.vector[3]);
    case DVAR_TYPE_INT:
        return va("%i", value.integer);
    case DVAR_TYPE_ENUM:
        iassert(value.integer >= 0 && value.integer < dvar->domain.enumeration.stringCount || value.integer == 0);
        if (!dvar->domain.enumeration.stringCount)
            return "";
        return dvar->domain.enumeration.strings[value.integer];
    case DVAR_TYPE_STRING:
        iassert(value.string);
        return va("%s", value.string);
    case DVAR_TYPE_COLOR:
        return va("%g %g %g %g", value.color[0] * 0.003921568859368563, value.color[1] * 0.003921568859368563,
            value.color[2] * 0.003921568859368563, value.color[3] * 0.003921568859368563);
    default:
        vassert(false, "unhandled dvar type '%i'", dvar->type);
        return "";
    }
}

// jb_mp_s: 0x10275EA0
const char *__cdecl Dvar_DisplayableValue(const dvar_s *dvar)
{
    iassert(dvar);
    DvarLock lock(s_dvarLock);
    return Dvar_ValueToString(dvar, dvar->current);
}

// jb_mp_s: 0x10275E50
const char *__cdecl Dvar_DisplayableResetValue(const dvar_s *dvar)
{
    iassert(dvar);
    DvarLock lock(s_dvarLock);
    return Dvar_ValueToString(dvar, dvar->reset);
}

// jb_mp_s: 0x10275E00
const char *__cdecl Dvar_DisplayableLatchedValue(const dvar_s *dvar)
{
    iassert(dvar);
    DvarLock lock(s_dvarLock);
    return Dvar_ValueToString(dvar, dvar->latched);
}

static int Dvar_VectorComponents(uint8_t type)
{
    return type - DVAR_TYPE_FLOAT_2 + 2;
}

static bool Dvar_VectorInDomain(const float *vector, int components, float min, float max)
{
    for (int channel = 0; channel < components; ++channel)
    {
        if (min > vector[channel] || vector[channel] > max)
            return false;
    }
    return true;
}

// jb_mp_s: 0x10275920
bool __cdecl Dvar_ValueInDomain(uint8_t type, DvarValue value, DvarLimits domain)
{
    switch (type)
    {
    case DVAR_TYPE_BOOL:
    case DVAR_TYPE_STRING:
    case DVAR_TYPE_COLOR:
        return true;
    case DVAR_TYPE_FLOAT:
        return Dvar_VectorInDomain(&value.value, 1, domain.value.min, domain.value.max);
    case DVAR_TYPE_FLOAT_2:
    case DVAR_TYPE_FLOAT_3:
    case DVAR_TYPE_FLOAT_4:
        return Dvar_VectorInDomain(value.vector, Dvar_VectorComponents(type), domain.vector.min, domain.vector.max);
    case DVAR_TYPE_INT:
        return value.integer >= domain.integer.min && value.integer <= domain.integer.max;
    case DVAR_TYPE_ENUM:
        return value.integer >= 0 && value.integer < domain.enumeration.stringCount || value.integer == 0;
    default:
        vassert(false, "unhandled dvar type '%i'", type);
        return false;
    }
}

// jb_mp_s: 0x10274DF0
static void Dvar_VectorDomainToString(int components, DvarLimits domain, char *outBuffer, uint32_t outBufferLen)
{
    if (domain.vector.min == -FLT_MAX)
    {
        if (domain.vector.max == FLT_MAX)
            _snprintf(outBuffer, outBufferLen, "Domain is any %iD vector", components);
        else
            _snprintf(outBuffer, outBufferLen, "Domain is any %iD vector with components %g or smaller", components,
                domain.vector.max);
    }
    else if (domain.vector.max == FLT_MAX)
    {
        _snprintf(outBuffer, outBufferLen, "Domain is any %iD vector with components %g or bigger", components,
            domain.vector.min);
    }
    else
    {
        _snprintf(outBuffer, outBufferLen, "Domain is any %iD vector with components from %g to %g", components,
            domain.vector.min, domain.vector.max);
    }
}

// jb_mp_s: 0x102755C0
static const char *Dvar_DomainToString_Internal(
    uint8_t type,
    DvarLimits domain,
    char *outBuffer,
    uint32_t outBufferLen,
    int *outLineCount)
{
    iassert(outBuffer);
    iassert(outBufferLen > 0);

    char *const outBufferEnd = outBuffer + outBufferLen;
    if (outLineCount)
        *outLineCount = 0;
    switch (type)
    {
    case DVAR_TYPE_BOOL:
        _snprintf(outBuffer, outBufferLen, "Domain is 0 or 1");
        break;
    case DVAR_TYPE_FLOAT:
        if (domain.value.min == -FLT_MAX)
        {
            if (domain.value.max == FLT_MAX)
                _snprintf(outBuffer, outBufferLen, "Domain is any number");
            else
                _snprintf(outBuffer, outBufferLen, "Domain is any number %g or smaller", domain.value.max);
        }
        else if (domain.value.max == FLT_MAX)
        {
            _snprintf(outBuffer, outBufferLen, "Domain is any number %g or bigger", domain.value.min);
        }
        else
        {
            _snprintf(outBuffer, outBufferLen, "Domain is any number from %g to %g", domain.value.min, domain.value.max);
        }
        break;
    case DVAR_TYPE_FLOAT_2:
    case DVAR_TYPE_FLOAT_3:
    case DVAR_TYPE_FLOAT_4:
        Dvar_VectorDomainToString(Dvar_VectorComponents(type), domain, outBuffer, outBufferLen);
        break;
    case DVAR_TYPE_INT:
        if (domain.integer.min == INT_MIN)
        {
            if (domain.integer.max == INT_MAX)
                _snprintf(outBuffer, outBufferLen, "Domain is any integer");
            else
                _snprintf(outBuffer, outBufferLen, "Domain is any integer %i or smaller", domain.integer.max);
        }
        else if (domain.integer.max == INT_MAX)
        {
            _snprintf(outBuffer, outBufferLen, "Domain is any integer %i or bigger", domain.integer.min);
        }
        else
        {
            _snprintf(outBuffer, outBufferLen, "Domain is any integer from %i to %i", domain.integer.min,
                domain.integer.max);
        }
        break;
    case DVAR_TYPE_ENUM:
    {
        int charsWritten = _snprintf(outBuffer, outBufferLen, "Domain is one of the following:");
        char *outBufferWalk = outBuffer;
        for (int stringIndex = 0; charsWritten >= 0 && stringIndex < domain.enumeration.stringCount; ++stringIndex)
        {
            outBufferWalk += charsWritten;
            charsWritten = _snprintf(outBufferWalk, outBufferEnd - outBufferWalk, "\n  %2i: %s", stringIndex,
                domain.enumeration.strings[stringIndex]);
            if (charsWritten >= 0 && outLineCount)
                ++*outLineCount;
        }
        break;
    }
    case DVAR_TYPE_STRING:
        _snprintf(outBuffer, outBufferLen, "Domain is any text");
        break;
    case DVAR_TYPE_COLOR:
        _snprintf(outBuffer, outBufferLen, "Domain is any 4-component color, in RGBA format");
        break;
    default:
        vassert(false, "unhandled dvar type '%i'", type);
        *outBuffer = 0;
        break;
    }
    *(outBufferEnd - 1) = 0;
    return outBuffer;
}

// SUQOS: DEVIATION - for the console in the window
std::string Dvar_GetDomainText(const dvar_s *dvar)
{
    char buffer[4096];
    return Dvar_DomainToString_Internal(dvar->type, dvar->domain, buffer, sizeof(buffer), nullptr);
}

// jb_mp_s: 0x10276810
void __cdecl Dvar_PrintDomain(uint8_t type, DvarLimits domain)
{
    char domainBuffer[1024];

    Com_Printf(CON_CHANNEL_SYSTEM, "  %s\n",
        Dvar_DomainToString_Internal(type, domain, domainBuffer, sizeof(domainBuffer), nullptr));
}

// jb_mp_s: 0x102753C0
static bool Dvar_ValuesEqual(uint8_t type, DvarValue val0, DvarValue val1)
{
    switch (type)
    {
    case DVAR_TYPE_BOOL:
        return val0.enabled == val1.enabled;
    case DVAR_TYPE_FLOAT:
        return val0.value == val1.value;
    case DVAR_TYPE_FLOAT_2:
    case DVAR_TYPE_FLOAT_3:
    case DVAR_TYPE_FLOAT_4:
        return std::equal(val0.vector, val0.vector + Dvar_VectorComponents(type), val1.vector);
    case DVAR_TYPE_INT:
    case DVAR_TYPE_ENUM:
    case DVAR_TYPE_COLOR:
        return val0.integer == val1.integer;
    case DVAR_TYPE_STRING:
        iassert(val0.string);
        iassert(val1.string);
        return strcmp(val0.string, val1.string) == 0;
    default:
        vassert(false, "unhandled dvar type '%i'", type);
        return false;
    }
}

// jb_mp_s: 0x102760C0
bool __cdecl Dvar_HasLatchedValue(const dvar_s *dvar)
{
    return !Dvar_ValuesEqual(dvar->type, dvar->current, dvar->latched);
}

// jb_mp_s: 0x10276040
static dvar_s *Dvar_FindMalleableVar(const char *dvarName)
{
    const int hash = generateHashValue(dvarName);
    DvarLock lock(s_dvarLock);
    for (dvar_s *var = s_dvarHashTable[hash]; var; var = var->hashNext)
    {
        if (!I_stricmp(dvarName, var->name))
            return var;
    }
    return nullptr;
}

const dvar_s *__cdecl Dvar_FindVar(const char *dvarName)
{
    return Dvar_FindMalleableVar(dvarName);
}

// jb_mp_s: 0x10274DE0
void __cdecl Dvar_ClearModified(dvar_s *dvar)
{
    iassert(dvar);
    dvar->modified = false;
}

static void Dvar_ClampVectorToDomain(float *vector, int components, float min, float max)
{
    for (int channel = 0; channel < components; ++channel)
    {
        if (min > vector[channel])
            vector[channel] = min;
        else if (vector[channel] > max)
            vector[channel] = max;
    }
}

// jb_mp_s: 0x10275B20
static DvarValue Dvar_ClampValueToDomain(uint8_t type, DvarValue value, DvarValue resetValue, DvarLimits domain)
{
    switch (type)
    {
    case DVAR_TYPE_BOOL:
    case DVAR_TYPE_STRING:
    case DVAR_TYPE_COLOR:
        break;
    case DVAR_TYPE_FLOAT:
        Dvar_ClampVectorToDomain(&value.value, 1, domain.value.min, domain.value.max);
        break;
    case DVAR_TYPE_FLOAT_2:
    case DVAR_TYPE_FLOAT_3:
    case DVAR_TYPE_FLOAT_4:
        Dvar_ClampVectorToDomain(value.vector, Dvar_VectorComponents(type), domain.vector.min, domain.vector.max);
        break;
    case DVAR_TYPE_INT:
        iassert(domain.integer.min <= domain.integer.max);
        if (value.integer < domain.integer.min)
            value.integer = domain.integer.min;
        else if (value.integer > domain.integer.max)
            value.integer = domain.integer.max;
        break;
    case DVAR_TYPE_ENUM:
        if (value.integer < 0 || value.integer >= domain.enumeration.stringCount)
            value.integer = resetValue.integer;
        break;
    default:
        vassert(false, "unhandled dvar type '%i'", type);
        break;
    }
    return value;
}

static bool Dvar_StringToBool(const char *string)
{
    iassert(string);
    return atoi(string) != 0;
}

static int Dvar_StringToInt(const char *string)
{
    iassert(string);
    return atoi(string);
}

static float Dvar_StringToFloat(const char *string)
{
    iassert(string);
    return (float)atof(string);
}

static uint8_t Dvar_PackColorChannel(float channel, float bias)
{
    return (uint8_t)SnapFloatToInt(I_fclamp(channel, 0.0f, 1.0f) * 255.0f + bias);
}

// jb_mp_s: 0x10276150
static void Dvar_StringToColor(const char *string, uint8_t *color)
{
    float colorVec[4] = {};

    iassert(string);
    sscanf(string, "%g %g %g %g", &colorVec[0], &colorVec[1], &colorVec[2], &colorVec[3]);
    for (int channel = 0; channel < 4; ++channel)
        color[channel] = Dvar_PackColorChannel(colorVec[channel], 0.0f);
}

// jb_mp_s: 0x10276330
static int Dvar_StringToEnum(const DvarLimits *domain, const char *string)
{
    iassert(domain);
    iassert(string);
    const int stringCount = domain->enumeration.stringCount;
    for (int stringIndex = 0; stringIndex < stringCount; ++stringIndex)
    {
        if (!I_stricmp(string, domain->enumeration.strings[stringIndex]))
            return stringIndex;
    }
    int number = 0;
    for (const char *digit = string; *digit; ++digit)
    {
        if (*digit < '0' || *digit > '9')
            return DVAR_INVALID_ENUM_INDEX;
        number = 10 * number + *digit - '0';
    }
    if (number >= 0 && number < stringCount)
        return number;
    const int stringLen = (int)strlen(string);
    for (int stringIndex = 0; stringIndex < stringCount; ++stringIndex)
    {
        if (!I_strnicmp(string, domain->enumeration.strings[stringIndex], stringLen))
            return stringIndex;
    }
    return DVAR_INVALID_ENUM_INDEX;
}

// jb_mp_s: 0x10276500, 0x10275EF0 (vec4)
static DvarValue Dvar_StringToValue(uint8_t type, DvarLimits domain, const char *string)
{
    DvarValue value = {};

    iassert(string);
    switch (type)
    {
    case DVAR_TYPE_BOOL:
        value.enabled = Dvar_StringToBool(string);
        break;
    case DVAR_TYPE_FLOAT:
        value.value = Dvar_StringToFloat(string);
        break;
    case DVAR_TYPE_FLOAT_2:
        sscanf(string, "%g %g", &value.vector[0], &value.vector[1]);
        break;
    case DVAR_TYPE_FLOAT_3:
        sscanf(string, "%g %g %g", &value.vector[0], &value.vector[1], &value.vector[2]);
        break;
    case DVAR_TYPE_FLOAT_4:
        sscanf(string, "%g %g %g %g", &value.vector[0], &value.vector[1], &value.vector[2], &value.vector[3]);
        break;
    case DVAR_TYPE_INT:
        value.integer = Dvar_StringToInt(string);
        break;
    case DVAR_TYPE_ENUM:
        value.integer = Dvar_StringToEnum(&domain, string);
        break;
    case DVAR_TYPE_STRING:
        value.string = string;
        break;
    case DVAR_TYPE_COLOR:
        Dvar_StringToColor(string, value.color);
        break;
    default:
        vassert(false, "unhandled dvar type '%i'", type);
        break;
    }
    return value;
}

// jb_mp_s: 0x102766D0
const char *__cdecl Dvar_GetVariantString(const char *dvarName)
{
    return Dvar_GetVariantStringWithDefault(dvarName, "");
}

const char *__cdecl Dvar_GetVariantStringWithDefault(const char *dvarName, const char *defaultValue)
{
    const dvar_s *dvar = Dvar_FindVar(dvarName);
    return dvar ? Dvar_DisplayableValue(dvar) : defaultValue;
}

// The current, latched and reset value of a string dvar share one copy when the texts are the same.
// SUQOS: DEVIATION - the DLL keeps texts of up to 11 characters inside the value itself (Dvar_CopyString, 0x102768A0;
// Dvar_WeakCopyString, 0x10276000). Nothing outside these functions can see that.
static bool Dvar_IsStringShared(const char *string, DvarValue other0, DvarValue other1)
{
    return string == other0.string || string == other1.string;
}

static void Dvar_ReleaseString(DvarValue *value, DvarValue other0, DvarValue other1)
{
    if (value->string && !Dvar_IsStringShared(value->string, other0, other1))
        FreeString(value->string);
    value->string = nullptr;
}

// jb_mp_s: 0x10276E70
static void Dvar_ReleaseCurrentString(dvar_s *dvar)
{
    Dvar_ReleaseString(&dvar->current, dvar->latched, dvar->reset);
}

// jb_mp_s: 0x10276E50
static void Dvar_ReleaseLatchedString(dvar_s *dvar)
{
    Dvar_ReleaseString(&dvar->latched, dvar->current, dvar->reset);
}

// jb_mp_s: 0x10276E30
static void Dvar_ReleaseResetString(dvar_s *dvar)
{
    Dvar_ReleaseString(&dvar->reset, dvar->current, dvar->latched);
}

// jb_mp_s: 0x10276C50 (reset), 0x10276CF0 (latched), 0x10276D90 (current)
static const char *Dvar_ShareOrCopyString(const char *string, DvarValue other0, DvarValue other1)
{
    iassert(string);
    if (other0.string && (string == other0.string || !strcmp(string, other0.string)))
        return other0.string;
    if (other1.string && (string == other1.string || !strcmp(string, other1.string)))
        return other1.string;
    return CopyString(string);
}

// The new text may be the old text of the same value, so it is taken before the old one goes.
static void Dvar_SetCurrentString(dvar_s *dvar, const char *string)
{
    if (string == dvar->current.string)
        return;
    const char *newString = Dvar_ShareOrCopyString(string, dvar->latched, dvar->reset);
    Dvar_ReleaseCurrentString(dvar);
    dvar->current.string = newString;
}

static void Dvar_SetLatchedString(dvar_s *dvar, const char *string)
{
    if (string == dvar->latched.string)
        return;
    const char *newString = Dvar_ShareOrCopyString(string, dvar->current, dvar->reset);
    Dvar_ReleaseLatchedString(dvar);
    dvar->latched.string = newString;
}

static void Dvar_SetResetString(dvar_s *dvar, const char *string)
{
    if (string == dvar->reset.string)
        return;
    const char *newString = Dvar_ShareOrCopyString(string, dvar->current, dvar->latched);
    Dvar_ReleaseResetString(dvar);
    dvar->reset.string = newString;
}

static void Dvar_CopyValue(uint8_t type, DvarValue *dest, DvarValue value)
{
    if (type >= DVAR_TYPE_FLOAT_2 && type <= DVAR_TYPE_FLOAT_4)
        std::copy_n(value.vector, Dvar_VectorComponents(type), dest->vector);
    else
        *dest = value;
}

// jb_mp_s: 0x10277000
static void Dvar_UpdateResetValue(dvar_s *dvar, DvarValue value)
{
    iassert(dvar);
    if (dvar->type == DVAR_TYPE_STRING)
        Dvar_SetResetString(dvar, value.string);
    else
        Dvar_CopyValue(dvar->type, &dvar->reset, value);
}

// jb_mp_s: 0x10276E90
static void Dvar_UpdateValue(dvar_s *dvar, DvarValue value)
{
    iassert(dvar);
    if (dvar->type == DVAR_TYPE_STRING)
    {
        Dvar_SetCurrentString(dvar, value.string);
        Dvar_SetLatchedString(dvar, dvar->current.string);
    }
    else
    {
        Dvar_CopyValue(dvar->type, &dvar->current, value);
        Dvar_CopyValue(dvar->type, &dvar->latched, value);
    }
}

// jb_mp_s: 0x102772F0
static void Dvar_SetLatchedValue(dvar_s *dvar, DvarValue value)
{
    if (dvar->type == DVAR_TYPE_STRING)
        Dvar_SetLatchedString(dvar, value.string);
    else
        Dvar_CopyValue(dvar->type, &dvar->latched, value);
}

static void Dvar_FreeNameString(const char *name)
{
    FreeString(name);
}

// jb_mp_s: 0x10276940
static const char *Dvar_AllocNameString(const char *name)
{
    return CopyString(name);
}

// jb_mp_s: 0x10277620
void __cdecl Dvar_SetVariant(dvar_s *dvar, DvarValue value, DvarSetSource source)
{
    iassert(dvar);
    iassert(dvar->name);
    DvarLock lock(s_dvarLock);
    Dvar_SetVariantLocked(dvar, value, source);
}

static void Dvar_SetVariantLocked(dvar_s *dvar, DvarValue value, DvarSetSource source)
{
    while (true)
    {
        if (Com_LogFileOpen())
        {
            char string[DVAR_MAX_STRING];
            Com_sprintf(string, sizeof(string), "      dvar set %s %s\n", dvar->name, Dvar_ValueToString(dvar, value));
            Com_PrintMessage(CON_CHANNEL_LOGFILEONLY, string, 0);
        }
        if (Dvar_ValueInDomain(dvar->type, value, dvar->domain))
            break;
        // The text of a wrong enum index would be read past the list, so the number is shown.
        Com_Printf(CON_CHANNEL_SYSTEM, "'%s' is not a valid value for dvar '%s'\n",
            dvar->type == DVAR_TYPE_ENUM ? va("%i", value.integer) : Dvar_ValueToString(dvar, value), dvar->name);
        Dvar_PrintDomain(dvar->type, dvar->domain);
        // SUQOS: DEVIATION - the DLL loops for ever when the reset value is wrong too.
        if (dvar->type != DVAR_TYPE_ENUM || !Dvar_ValueInDomain(dvar->type, dvar->reset, dvar->domain))
            return;
        value = dvar->reset;
    }
    if (source == DVAR_SOURCE_EXTERNAL || source == DVAR_SOURCE_SCRIPT)
    {
        if ((dvar->flags & DVAR_ROM) != 0)
        {
            Com_Printf(CON_CHANNEL_SYSTEM, "%s is read only.\n", dvar->name);
            return;
        }
        if ((dvar->flags & DVAR_INIT) != 0)
        {
            Com_Printf(CON_CHANNEL_SYSTEM, "%s is write protected.\n", dvar->name);
            return;
        }
        if (source == DVAR_SOURCE_EXTERNAL && (dvar->flags & DVAR_CHEAT) != 0 && Dvar_AreCheatsOff())
        {
            Com_Printf(CON_CHANNEL_SYSTEM, "%s is cheat protected.\n", dvar->name);
            return;
        }
        if ((dvar->flags & DVAR_LATCH) != 0)
        {
            Dvar_SetLatchedValue(dvar, value);
            if (Dvar_HasLatchedValue(dvar))
                Com_Printf(CON_CHANNEL_SYSTEM, "%s will be changed upon restarting.\n", dvar->name);
            return;
        }
    }
    if (Dvar_ValuesEqual(dvar->type, dvar->current, value))
    {
        Dvar_SetLatchedValue(dvar, dvar->current);
        return;
    }
    dvar_modifiedFlags |= dvar->flags;
    Dvar_UpdateValue(dvar, value);
    dvar->modified = true;
}

// jb_mp_s: 0x10276980
const dvar_s *__cdecl Dvar_RegisterNew(
    const char *dvarName,
    uint8_t type,
    uint32_t flags,
    DvarValue value,
    DvarLimits domain,
    const char *description)
{
    std::unique_lock<std::recursive_mutex> lock(s_dvarLock);
    if (dvarCount >= DVAR_MAX)
    {
        lock.unlock();
        Com_Error(ERR_FATAL, "Can't create dvar '%s': %i dvars already exist", dvarName, DVAR_MAX);
        return nullptr;
    }
    dvar_s *dvar = &s_dvarPool[dvarCount];
    s_dvarConfigFlags[dvarCount] = 0;
    *dvar = {};
    dvar->type = type;
    dvar->name = (flags & DVAR_EXTERNAL) != 0 ? Dvar_AllocNameString(dvarName) : dvarName;
    if (type == DVAR_TYPE_STRING)
    {
        iassert(value.string);
        value.string = CopyString(value.string);
    }
    Dvar_CopyValue(type, &dvar->current, value);
    Dvar_CopyValue(type, &dvar->latched, value);
    Dvar_CopyValue(type, &dvar->reset, value);
    dvar->domain = domain;
    dvar->flags = flags;
    dvar->description = description;

    // After the ones with the same name, as in the DLL's list.
    dvar_s **const sortedEnd = s_sortedDvars + dvarCount;
    dvar_s **const place = std::upper_bound(s_sortedDvars, sortedEnd, dvar, CompareDvars);
    std::move_backward(place, sortedEnd, sortedEnd + 1);
    *place = dvar;
    ++dvarCount;

    const int hash = generateHashValue(dvarName);
    dvar->hashNext = s_dvarHashTable[hash];
    s_dvarHashTable[hash] = dvar;
    return dvar;
}

// jb_mp_s: 0x10277410
void __cdecl Dvar_MakeExplicitType(
    dvar_s *dvar,
    const char *dvarName,
    uint8_t type,
    uint32_t flags,
    DvarValue resetValue,
    DvarLimits domain)
{
    iassert(dvar->type == DVAR_TYPE_STRING);
    DvarLock lock(s_dvarLock);
    const std::string currentString = dvar->current.string;
    const std::string resetString = type == DVAR_TYPE_STRING ? resetValue.string : "";
    if (type == DVAR_TYPE_STRING)
        resetValue.string = resetString.c_str();

    DvarValue castValue = resetValue;
    if ((flags & DVAR_ROM) == 0 && ((flags & DVAR_CHEAT) == 0 || !Dvar_AreCheatsOff()))
    {
        castValue = Dvar_StringToValue(type, domain, currentString.c_str());
        castValue = Dvar_ClampValueToDomain(type, castValue, resetValue, domain);
    }
    Dvar_ReleaseCurrentString(dvar);
    Dvar_ReleaseLatchedString(dvar);
    Dvar_ReleaseResetString(dvar);
    dvar->type = type;
    dvar->domain = domain;
    Dvar_UpdateResetValue(dvar, resetValue);
    Dvar_UpdateValue(dvar, castValue);
    dvar_modifiedFlags |= flags;
}

// jb_mp_s: 0x10277120
static void Dvar_PerformUnregistration(dvar_s *dvar)
{
    iassert(dvar);
    if ((dvar->flags & DVAR_EXTERNAL) == 0)
    {
        dvar->flags |= DVAR_EXTERNAL;
        dvar->name = Dvar_AllocNameString(dvar->name);
    }
    if (dvar->type != DVAR_TYPE_STRING)
    {
        const std::string latchedString = Dvar_ValueToString(dvar, dvar->latched);
        const std::string resetString = Dvar_ValueToString(dvar, dvar->reset);
        dvar->current.string = nullptr;
        dvar->latched.string = nullptr;
        dvar->reset.string = nullptr;
        dvar->type = DVAR_TYPE_STRING;
        Dvar_SetCurrentString(dvar, latchedString.c_str());
        Dvar_SetLatchedString(dvar, dvar->current.string);
        Dvar_SetResetString(dvar, resetString.c_str());
    }
}

// jb_mp_s: 0x102781F0
void __cdecl Dvar_ReinterpretDvar(
    dvar_s *dvar,
    const char *dvarName,
    uint8_t type,
    uint32_t flags,
    DvarValue value,
    DvarLimits domain)
{
    if ((dvar->flags & DVAR_EXTERNAL) == 0 || (flags & DVAR_EXTERNAL) != 0)
        return;
    Dvar_PerformUnregistration(dvar);
    Dvar_FreeNameString(dvar->name);
    dvar->flags &= ~DVAR_EXTERNAL;
    dvar->name = dvarName;
    Dvar_MakeExplicitType(dvar, dvarName, type, flags, value, domain);
}

// jb_mp_s: 0x102783C0
void __cdecl Dvar_Reregister(
    dvar_s *dvar,
    const char *dvarName,
    uint8_t type,
    uint32_t flags,
    DvarValue resetValue,
    DvarLimits domain,
    const char *description)
{
    iassert(dvar);
    iassert(dvarName);
    vassert(dvar->type == type || (dvar->flags & DVAR_EXTERNAL), "%s: %i != %i", dvarName, dvar->type, type);

    DvarLock lock(s_dvarLock);
    if (((flags ^ dvar->flags) & DVAR_EXTERNAL) != 0)
        Dvar_ReinterpretDvar(dvar, dvarName, type, flags, resetValue, domain);
    if ((dvar->flags & DVAR_EXTERNAL) != 0 && dvar->type != type)
        Dvar_MakeExplicitType(dvar, dvarName, type, flags, resetValue, domain);
    // The name of an external dvar is freed at the shutdown, so a constant one must be copied first.
    if ((flags & DVAR_EXTERNAL) != 0 && (dvar->flags & DVAR_EXTERNAL) == 0)
        dvar->name = Dvar_AllocNameString(dvar->name);
    dvar->flags |= flags;
    if (description)
        dvar->description = description;
    if ((dvar->flags & DVAR_CHEAT) != 0 && Dvar_AreCheatsOff())
    {
        Dvar_SetVariantLocked(dvar, dvar->reset, DVAR_SOURCE_INTERNAL);
        Dvar_SetLatchedValue(dvar, dvar->reset);
    }
    if ((dvar->flags & DVAR_LATCH) != 0)
        Dvar_SetVariantLocked(dvar, dvar->latched, DVAR_SOURCE_INTERNAL);
}

// SUQOS: DEVIATION - other defaults, limits and flags than those of the stock game, for the Client mod's
// Dvar_RegisterNew hook.
static std::vector<DvarOverride> s_dvarOverrides;

static void Dvar_ApplyOverride(
    const DvarOverride &change, uint8_t type, uint32_t *flags, DvarValue *value, DvarLimits *domain)
{
    *flags = (*flags & ~change.removeFlags) | change.addFlags;
    if (change.hasLimits && type == DVAR_TYPE_FLOAT)
    {
        domain->value.min = change.min;
        domain->value.max = change.max;
    }
    else if (change.hasLimits && type == DVAR_TYPE_INT)
    {
        domain->integer.min = (int)change.min;
        domain->integer.max = (int)change.max;
    }
    if (change.names && type == DVAR_TYPE_ENUM)
    {
        domain->enumeration.strings = (const char **)change.names;
        domain->enumeration.stringCount = 0;
        while (change.names[domain->enumeration.stringCount])
            ++domain->enumeration.stringCount;
    }
    if (change.value)
        *value = Dvar_StringToValue(type, *domain, change.value);
}

void Dvar_AddOverride(const DvarOverride &change)
{
    s_dvarOverrides.push_back(change);
    dvar_s *const dvar = Dvar_FindMalleableVar(change.name);
    if (!dvar || dvar->flags & DVAR_EXTERNAL)
        return;
    const bool hasDefault = Dvar_ValuesEqual(dvar->type, dvar->current, dvar->reset);
    DvarValue value = dvar->reset;
    Dvar_ApplyOverride(change, dvar->type, &dvar->flags, &value, &dvar->domain);
    if (!change.value)
        return;
    Dvar_UpdateResetValue(dvar, value);
    if (hasDefault)
        Dvar_UpdateValue(dvar, value);
}

// jb_mp_s: 0x10278960
const dvar_s *__cdecl Dvar_RegisterVariant(
    const char *dvarName,
    uint8_t type,
    uint32_t flags,
    DvarValue value,
    DvarLimits domain,
    const char *description)
{
    iassert(dvarName);
    iassert((flags & DVAR_EXTERNAL) || CanKeepStringPointer(dvarName));
    for (const DvarOverride &change : s_dvarOverrides)
        if (!(flags & DVAR_EXTERNAL) && !I_stricmp(change.name, dvarName))
            Dvar_ApplyOverride(change, type, &flags, &value, &domain);
    dvar_s *dvar = Dvar_FindMalleableVar(dvarName);
    if (!dvar)
        return Dvar_RegisterNew(dvarName, type, flags, value, domain, description);
    Dvar_Reregister(dvar, dvarName, type, flags, value, domain, description);
    return dvar;
}

// jb_mp_s: 0x10278E60
const dvar_s *__cdecl Dvar_RegisterBool(const char *dvarName, bool value, uint32_t flags, const char *description)
{
    DvarValue dvarValue = {};
    dvarValue.enabled = value;
    return Dvar_RegisterVariant(dvarName, DVAR_TYPE_BOOL, flags, dvarValue, DvarLimits{}, description);
}

// jb_mp_s: 0x10274CE0
const dvar_t *__cdecl Dvar_RegisterInt(
    const char *dvarName,
    int value,
    int min,
    int max,
    uint32_t flags,
    const char *description)
{
    DvarValue dvarValue = {};
    dvarValue.integer = value;
    DvarLimits dvarDomain = {};
    dvarDomain.integer.min = min;
    dvarDomain.integer.max = max;
    return Dvar_RegisterVariant(dvarName, DVAR_TYPE_INT, flags, dvarValue, dvarDomain, description);
}

// jb_mp_s: 0x10274C30
const dvar_s *__cdecl Dvar_RegisterFloat(
    const char *dvarName,
    float value,
    float min,
    float max,
    uint32_t flags,
    const char *description)
{
    DvarValue dvarValue = {};
    dvarValue.value = value;
    DvarLimits dvarDomain = {};
    dvarDomain.value.min = min;
    dvarDomain.value.max = max;
    return Dvar_RegisterVariant(dvarName, DVAR_TYPE_FLOAT, flags, dvarValue, dvarDomain, description);
}

static const dvar_s *Dvar_RegisterVector(
    const char *dvarName,
    uint8_t type,
    std::initializer_list<float> value,
    float min,
    float max,
    uint32_t flags,
    const char *description)
{
    DvarValue dvarValue = {};
    std::copy(value.begin(), value.end(), dvarValue.vector);
    DvarLimits dvarDomain = {};
    dvarDomain.vector.min = min;
    dvarDomain.vector.max = max;
    return Dvar_RegisterVariant(dvarName, type, flags, dvarValue, dvarDomain, description);
}

// jb_mp_s: 0x10278DD0
const dvar_s *__cdecl Dvar_RegisterVec2(
    const char *dvarName,
    float x,
    float y,
    float min,
    float max,
    uint32_t flags,
    const char *description)
{
    return Dvar_RegisterVector(dvarName, DVAR_TYPE_FLOAT_2, { x, y }, min, max, flags, description);
}

// jb_mp_s: 0x10278D30
const dvar_s *__cdecl Dvar_RegisterVec3(
    const char *dvarName,
    float x,
    float y,
    float z,
    float min,
    float max,
    uint32_t flags,
    const char *description)
{
    return Dvar_RegisterVector(dvarName, DVAR_TYPE_FLOAT_3, { x, y, z }, min, max, flags, description);
}

// jb_mp_s: 0x102752F0
const dvar_s *__cdecl Dvar_RegisterVec4(
    const char *dvarName,
    float x,
    float y,
    float z,
    float w,
    float min,
    float max,
    uint32_t flags,
    const char *description)
{
    return Dvar_RegisterVector(dvarName, DVAR_TYPE_FLOAT_4, { x, y, z, w }, min, max, flags, description);
}

// jb_mp_s: 0x10278CC0
const dvar_s *__cdecl Dvar_RegisterString(
    const char *dvarName,
    const char *value,
    uint32_t flags,
    const char *description)
{
    iassert(value);
    DvarValue dvarValue = {};
    dvarValue.string = value;
    return Dvar_RegisterVariant(dvarName, DVAR_TYPE_STRING, flags, dvarValue, DvarLimits{}, description);
}

// jb_mp_s: 0x10278C50
const dvar_s *__cdecl Dvar_RegisterEnum(
    const char *dvarName,
    const char **valueList,
    int defaultIndex,
    uint32_t flags,
    const char *description)
{
    iassert(valueList);
    DvarValue dvarValue = {};
    dvarValue.integer = defaultIndex;
    DvarLimits dvarDomain = {};
    dvarDomain.enumeration.strings = valueList;
    while (valueList[dvarDomain.enumeration.stringCount])
        ++dvarDomain.enumeration.stringCount;
    vassert(defaultIndex >= 0 && defaultIndex < dvarDomain.enumeration.stringCount || defaultIndex == 0,
        "(dvarName) = %s", dvarName);
    return Dvar_RegisterVariant(dvarName, DVAR_TYPE_ENUM, flags, dvarValue, dvarDomain, description);
}

// jb_mp_s: 0x10278A30
const dvar_s *__cdecl Dvar_RegisterColor(
    const char *dvarName,
    float r,
    float g,
    float b,
    float a,
    uint32_t flags,
    const char *description)
{
    DvarValue dvarValue = {};
    dvarValue.color[0] = Dvar_PackColorChannel(r, 0.001f);
    dvarValue.color[1] = Dvar_PackColorChannel(g, 0.001f);
    dvarValue.color[2] = Dvar_PackColorChannel(b, 0.001f);
    dvarValue.color[3] = Dvar_PackColorChannel(a, 0.001f);
    return Dvar_RegisterVariant(dvarName, DVAR_TYPE_COLOR, flags, dvarValue, DvarLimits{}, description);
}

// A dvar of another type than the setter's must be a string that no code has registered yet.
static void Dvar_AssertExternalString([[maybe_unused]] const dvar_s *dvar)
{
    vassert(dvar->type == DVAR_TYPE_STRING && (dvar->flags & DVAR_EXTERNAL), "%s: (dvar->type) = %i", dvar->name, dvar->type);
}

// jb_mp_s: 0x10274BA0
void __cdecl Dvar_SetBoolFromSource(dvar_s *dvar, bool value, DvarSetSource source)
{
    DvarValue newValue = {};

    iassert(dvar);
    if (dvar->type == DVAR_TYPE_BOOL)
        newValue.enabled = value;
    else
    {
        Dvar_AssertExternalString(dvar);
        newValue.string = value ? "1" : "0";
    }
    Dvar_SetVariant(dvar, newValue, source);
}

// jb_mp_s: 0x102780F0
void __cdecl Dvar_SetIntFromSource(dvar_s *dvar, int value, DvarSetSource source)
{
    char string[32];
    DvarValue newValue = {};

    iassert(dvar);
    if (dvar->type == DVAR_TYPE_INT || dvar->type == DVAR_TYPE_ENUM)
    {
        newValue.integer = value;
    }
    else
    {
        Dvar_AssertExternalString(dvar);
        Com_sprintf(string, sizeof(string), "%i", value);
        newValue.string = string;
    }
    Dvar_SetVariant(dvar, newValue, source);
}

// jb_mp_s: 0x10278030
void __cdecl Dvar_SetFloatFromSource(dvar_s *dvar, float value, DvarSetSource source)
{
    char string[32];
    DvarValue newValue = {};

    iassert(dvar);
    if (dvar->type == DVAR_TYPE_FLOAT)
    {
        newValue.value = value;
    }
    else
    {
        Dvar_AssertExternalString(dvar);
        Com_sprintf(string, sizeof(string), "%g", value);
        newValue.string = string;
    }
    Dvar_SetVariant(dvar, newValue, source);
}

// jb_mp_s: 0x10277F20
void __cdecl Dvar_SetVec3FromSource(dvar_s *dvar, float x, float y, float z, DvarSetSource source)
{
    char string[96];
    DvarValue newValue = {};

    iassert(dvar);
    if (dvar->type == DVAR_TYPE_FLOAT_3)
    {
        newValue.vector[0] = x;
        newValue.vector[1] = y;
        newValue.vector[2] = z;
    }
    else
    {
        Dvar_AssertExternalString(dvar);
        Com_sprintf(string, sizeof(string), "%g %g %g", x, y, z);
        newValue.string = string;
    }
    Dvar_SetVariant(dvar, newValue, source);
}

// jb_mp_s: 0x10277BC0
void __cdecl Dvar_SetColorFromSource(dvar_s *dvar, float r, float g, float b, float a, DvarSetSource source)
{
    char string[128];
    DvarValue newValue = {};

    iassert(dvar);
    if (dvar->type == DVAR_TYPE_COLOR)
    {
        newValue.color[0] = Dvar_PackColorChannel(r, 0.0f);
        newValue.color[1] = Dvar_PackColorChannel(g, 0.0f);
        newValue.color[2] = Dvar_PackColorChannel(b, 0.0f);
        newValue.color[3] = Dvar_PackColorChannel(a, 0.0f);
    }
    else
    {
        Dvar_AssertExternalString(dvar);
        Com_sprintf(string, sizeof(string), "%g %g %g %g", r, g, b, a);
        newValue.string = string;
    }
    Dvar_SetVariant(dvar, newValue, source);
}

// jb_mp_s: 0x10277E60
static void Dvar_SetStringFromSource(dvar_s *dvar, const char *string, DvarSetSource source)
{
    char stringCopy[DVAR_MAX_STRING];
    DvarValue newValue = {};

    iassert(dvar);
    iassert(string);
    vassert(dvar->type == DVAR_TYPE_STRING || dvar->type == DVAR_TYPE_ENUM, "%s: (dvar->type) = %i", dvar->name, dvar->type);
    if (dvar->type == DVAR_TYPE_STRING)
    {
        I_strncpyz(stringCopy, string, sizeof(stringCopy));
        newValue.string = stringCopy;
    }
    else
    {
        newValue.integer = Dvar_StringToEnum(&dvar->domain, string);
    }
    Dvar_SetVariant(dvar, newValue, source);
}

// jb_mp_s: 0x10277AB0
static void Dvar_SetFromStringFromSource(dvar_s *dvar, const char *string, DvarSetSource source)
{
    char buf[DVAR_MAX_STRING];

    iassert(dvar);
    iassert(string);
    I_strncpyz(buf, string, sizeof(buf));
    DvarValue newValue = Dvar_StringToValue(dvar->type, dvar->domain, buf);
    if (dvar->type == DVAR_TYPE_ENUM && newValue.integer == DVAR_INVALID_ENUM_INDEX)
    {
        Com_Printf(CON_CHANNEL_SYSTEM, "'%s' is not a valid value for dvar '%s'\n", buf, dvar->name);
        Dvar_PrintDomain(dvar->type, dvar->domain);
        newValue = dvar->reset;
    }
    Dvar_SetVariant(dvar, newValue, source);
}

void __cdecl Dvar_SetBool(dvar_s *dvar, bool value)
{
    Dvar_SetBoolFromSource(dvar, value, DVAR_SOURCE_INTERNAL);
}

void __cdecl Dvar_SetInt(dvar_s *dvar, int value)
{
    Dvar_SetIntFromSource(dvar, value, DVAR_SOURCE_INTERNAL);
}

void __cdecl Dvar_SetFloat(dvar_s *dvar, float value)
{
    Dvar_SetFloatFromSource(dvar, value, DVAR_SOURCE_INTERNAL);
}

void __cdecl Dvar_SetString(dvar_s *dvar, char *value)
{
    Dvar_SetStringFromSource(dvar, value, DVAR_SOURCE_INTERNAL);
}

// jb_mp_s: 0x10279130
void __cdecl Dvar_SetBoolByName(const char *dvarName, bool value)
{
    if (dvar_s *dvar = Dvar_FindMalleableVar(dvarName))
        Dvar_SetBool(dvar, value);
    else
        Dvar_RegisterString(dvarName, value ? "1" : "0", DVAR_EXTERNAL, "External Dvar");
}

// jb_mp_s: 0x10279010
void __cdecl Dvar_SetFloatByName(const char *dvarName, float value)
{
    char string[32];

    if (dvar_s *dvar = Dvar_FindMalleableVar(dvarName))
    {
        Dvar_SetFloat(dvar, value);
        return;
    }
    Com_sprintf(string, sizeof(string), "%g", value);
    Dvar_RegisterString(dvarName, string, DVAR_EXTERNAL, "External Dvar");
}

// jb_mp_s: 0x10278F80
const dvar_s *__cdecl Dvar_SetFromStringByNameFromSource(const char *dvarName, const char *string, DvarSetSource source)
{
    dvar_s *dvar = Dvar_FindMalleableVar(dvarName);
    if (!dvar)
        return Dvar_RegisterString(dvarName, string, DVAR_EXTERNAL, "External Dvar");
    Dvar_SetFromStringFromSource(dvar, string, source);
    return dvar;
}

// jb_mp_s: 0x102791D0
void __cdecl Dvar_SetFromStringByName(const char *dvarName, const char *string)
{
    Dvar_SetFromStringByNameFromSource(dvarName, string, DVAR_SOURCE_INTERNAL);
}

// jb_mp_s: 0x10279180
void __cdecl Dvar_SetCommand(const char *dvarName, char *string)
{
    dvar_s *dvar = (dvar_s *)Dvar_SetFromStringByNameFromSource(dvarName, string, DVAR_SOURCE_EXTERNAL);
    if (dvar && s_isLoadingAutoExec)
    {
        DvarLock lock(s_dvarLock);
        dvar->flags |= DVAR_AUTOEXEC;
        Dvar_UpdateResetValue(dvar, dvar->current);
    }
}

// jb_mp_s: 0x102775D0
void __cdecl Dvar_ChangeResetValue(dvar_s *dvar, DvarValue value)
{
    DvarLock lock(s_dvarLock);
    Dvar_UpdateResetValue(dvar, value);
}

// jb_mp_s: 0x10274B90
void __cdecl Dvar_AddFlags(dvar_s *dvar, int flags)
{
    iassert(dvar);
    dvar->flags |= flags;
}

// jb_mp_s: 0x10274B80
void __cdecl Dvar_AddConfigFlags(const dvar_s *dvar, uint16_t configFlags)
{
    iassert(dvar >= s_dvarPool && dvar < s_dvarPool + DVAR_MAX);
    s_dvarConfigFlags[dvar - s_dvarPool] |= configFlags;
}

uint16_t __cdecl Dvar_GetConfigFlags(const dvar_s *dvar)
{
    iassert(dvar >= s_dvarPool && dvar < s_dvarPool + DVAR_MAX);
    return s_dvarConfigFlags[dvar - s_dvarPool];
}

// jb_mp_s: 0x10277A60
void __cdecl Dvar_Reset(dvar_s *dvar, DvarSetSource setSource)
{
    iassert(dvar);
    Dvar_SetVariant(dvar, dvar->reset, setSource);
}

// jb_mp_s: 0x102782B0
// Used when the player profile changes. The dvars of gfxConfig.cfg stay, and so do the ones without any flag.
void __cdecl Dvar_ResetProfileDvars()
{
    for (const dvar_s *dvar : Dvar_CopySorted())
    {
        if (!Dvar_GetConfigFlags(dvar) && dvar->flags)
            Dvar_Reset((dvar_s *)dvar, DVAR_SOURCE_EXTERNAL);
    }
}

// jb_mp_s: 0x102791E0 (also inline in startMainMP, 0x10245A13)
void __cdecl Dvar_Init()
{
    dvar_cheats = Dvar_RegisterBool("sv_cheats", true, DVAR_SYSTEMINFO | DVAR_INIT, "External Dvar");
    // jb_mp_s: 0x10278EE0
    DWORD isEu = 0, size = sizeof(isEu);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Activision\\QuantumOfSolace", L"EU",
            RRF_RT_ANY | RRF_SUBKEY_WOW6432KEY, nullptr, &isEu, &size))
        isEu = 0;
    Dvar_RegisterBool("notESRBRatings", isEu != 0, DVAR_ROM, "True if the game is the EU version. False if US version.");
    Dvar_AddCommands();
}

// jb_mp_s: 0x10276400
char __cdecl Dvar_AnyLatchedValues()
{
    DvarLock lock(s_dvarLock);
    for (int dvarIter = 0; dvarIter < dvarCount; ++dvarIter)
    {
        if (Dvar_HasLatchedValue(&s_dvarPool[dvarIter]))
            return 1;
    }
    return 0;
}

// Not in QoS. Kept for callers outside this file; each goes when its last caller does.

static void Dvar_SetVectorFromSource(dvar_s *dvar, uint8_t type, std::initializer_list<float> vector, const char *string, DvarSetSource source)
{
    DvarValue newValue = {};

    if (dvar->type == type)
    {
        std::copy(vector.begin(), vector.end(), newValue.vector);
    }
    else
    {
        Dvar_AssertExternalString(dvar);
        newValue.string = string;
    }
    Dvar_SetVariant(dvar, newValue, source);
}

// devgui.cpp
void __cdecl Dvar_SetVec2FromSource(dvar_s *dvar, float x, float y, DvarSetSource source)
{
    char string[64];

    iassert(dvar);
    Com_sprintf(string, sizeof(string), "%g %g", x, y);
    Dvar_SetVectorFromSource(dvar, DVAR_TYPE_FLOAT_2, { x, y }, string, source);
}

// cg_uiviewer_mp.cpp, devgui.cpp, gfx_natives_engine.cpp
void __cdecl Dvar_SetVec4FromSource(dvar_s *dvar, float x, float y, float z, float w, DvarSetSource source)
{
    char string[128];

    iassert(dvar);
    Com_sprintf(string, sizeof(string), "%g %g %g %g", x, y, z, w);
    Dvar_SetVectorFromSource(dvar, DVAR_TYPE_FLOAT_4, { x, y, z, w }, string, source);
}

