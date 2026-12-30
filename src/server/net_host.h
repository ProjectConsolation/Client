#pragma once

// What the server, the client and the netchan need from the rest of the engine, and the small text tools they
// share. Everything goes through NetHost, so that net_check.cpp can run both ends alone.

#include <cstddef>
#include <cstdint>

namespace qos
{

enum NetErrorCode : int32_t
{
    NET_ERR_FATAL = 0,
    NET_ERR_DROP = 1,
    NET_ERR_SERVERDISCONNECT = 2,
    NET_ERR_DISCONNECT = 3,
};

// The channels of Com_Printf that are used here.
enum NetPrintChannel : int32_t
{
    NET_CHANNEL_DONTFILTER = 0,
    NET_CHANNEL_CLIENT = 14,
    NET_CHANNEL_SERVER = 15,
    NET_CHANNEL_SYSTEM = 16,
};

enum NetDvarType : int32_t
{
    NET_DVAR_BOOL,
    NET_DVAR_INT,
    NET_DVAR_FLOAT,
    NET_DVAR_STRING,
};

// Flags as in docs/DVARS.md.
enum NetDvarFlags : uint16_t
{
    NET_DVAR_ARCHIVE = 0x1,
    NET_DVAR_USERINFO = 0x2,
    NET_DVAR_SERVERINFO = 0x4,
    NET_DVAR_SYSTEMINFO = 0x8,
    NET_DVAR_INIT = 0x10,
    NET_DVAR_LATCH = 0x20,
    NET_DVAR_ROM = 0x40,
    NET_DVAR_CHEAT = 0x80,
    NET_DVAR_CODINFO = 0x100,
    NET_DVAR_SCRIPTINFO = 0x400,
    NET_DVAR_SAVED = 0x1000,
};

// The same layout as the current value of a dvar_s.
union NetDvarValue
{
    bool enabled;
    int32_t integer;
    float value;
    const char *string;
};

struct NetDvarDef
{
    const char *name;
    NetDvarType type;
    const char *defaultValue;
    double minimum;
    double maximum;
    uint16_t flags;
    const char *description;
};

// A tokenized command line. Quotes keep a token together. Like Cmd_TokenizeString, jb_mp_s: 0x103F4C80
class NetArgs
{
public:
    static constexpr int32_t MAX_TOKENS = 512;
    static constexpr int32_t MAX_TEXT = 8192;

    explicit NetArgs(const char *text, int32_t maxTokens = MAX_TOKENS);
    int32_t Count() const { return m_count; }
    const char *operator[](int32_t index) const { return index < m_count ? &m_text[m_offsets[index]] : ""; }
    int32_t Int(int32_t index) const;
    // The tokens from first on with a space between them.
    void Join(int32_t first, char *buffer, int32_t size) const;

private:
    int32_t m_count = 0;
    uint16_t m_offsets[MAX_TOKENS];
    char m_text[MAX_TEXT];
};

using NetCommandFunction = void (*)(const NetArgs &args);
using NetDvarVisitor = void (*)(const char *name, const char *value);

struct NetHost
{
    void (*print)(int32_t channel, const char *text) = nullptr;
    void (*printDeveloper)(int32_t channel, const char *text) = nullptr; // Com_DPrintf
    void (*printWarning)(int32_t channel, const char *text) = nullptr;
    void (*error)(int32_t code, const char *text) = nullptr; // Com_Error, must not return
    int32_t (*milliseconds)() = nullptr;                     // Sys_Milliseconds

    // The value stays valid and changes with the dvar. An existing dvar keeps its value.
    const NetDvarValue *(*registerDvar)(const NetDvarDef &def) = nullptr;
    const char *(*dvarString)(const char *name) = nullptr; // "" for an unknown dvar
    // From code, so ROM and CHEAT do not matter. An unknown dvar is made as "External Dvar".
    void (*setDvar)(const char *name, const char *value) = nullptr;
    bool (*isDvarModified)(const char *name) = nullptr;
    void (*clearDvarModified)(const char *name) = nullptr;
    void (*visitDvars)(uint16_t flags, NetDvarVisitor visitor) = nullptr; // sorted by name
    uint32_t (*dvarModifiedFlags)() = nullptr;                            // dvar_modifiedFlags
    void (*clearDvarModifiedFlags)(uint32_t flags) = nullptr;

    void (*addCommand)(const char *name, NetCommandFunction function) = nullptr;
    void (*addCommandText)(const char *text) = nullptr;    // Cbuf_AddText
    void (*insertCommandText)(const char *text) = nullptr; // Cbuf_InsertText
};

// Stops when a function is missing.
void Net_SetHost(const NetHost &host);
extern NetHost net_host;

// A dvar of the network code. Register it before use.
class NetDvar
{
public:
    constexpr NetDvar(NetDvarType type, const char *name, const char *defaultValue, double minimum, double maximum,
        uint16_t flags, const char *description)
        : m_def{name, type, defaultValue, minimum, maximum, flags, description}
    {
    }
    void Register() { m_value = net_host.registerDvar(m_def); }
    bool Enabled() const { return m_value->enabled; }
    int32_t Int() const { return m_value->integer; }
    float Float() const { return m_value->value; }
    const char *String() const { return m_value->string; }
    const char *Name() const { return m_def.name; }
    void Set(const char *value) const { net_host.setDvar(m_def.name, value); }
    void Set(int32_t value) const;
    bool IsModified() const { return net_host.isDvarModified(m_def.name); }
    void ClearModified() const { net_host.clearDvarModified(m_def.name); }

private:
    NetDvarDef m_def;
    const NetDvarValue *m_value = nullptr;
};

constexpr double NET_DVAR_INT_MAX = 0x7FFFFFFF;
constexpr double NET_DVAR_INT_MIN = -0x7FFFFFFF - 1.0;
constexpr double NET_DVAR_ANY = 3.4028234663852886e38; // -NET_DVAR_ANY to NET_DVAR_ANY

constexpr NetDvar NetDvarBool(const char *name, bool value, uint16_t flags, const char *description)
{
    return {NET_DVAR_BOOL, name, value ? "1" : "0", 0, 0, flags, description};
}
constexpr NetDvar NetDvarInt(const char *name, const char *value, double minimum, double maximum, uint16_t flags,
    const char *description)
{
    return {NET_DVAR_INT, name, value, minimum, maximum, flags, description};
}
constexpr NetDvar NetDvarFloat(const char *name, const char *value, double minimum, double maximum, uint16_t flags,
    const char *description)
{
    return {NET_DVAR_FLOAT, name, value, minimum, maximum, flags, description};
}
constexpr NetDvar NetDvarString(const char *name, const char *value, uint16_t flags, const char *description)
{
    return {NET_DVAR_STRING, name, value, 0, 0, flags, description};
}

void Net_Printf(int32_t channel, const char *format, ...);
void Net_DPrintf(int32_t channel, const char *format, ...);
void Net_PrintWarning(int32_t channel, const char *format, ...);
[[noreturn]] void Net_Error(int32_t code, const char *format, ...);

// ---- text ----

int32_t Net_StrICmp(const char *a, const char *b);
void Net_StrCpy(char *to, const char *from, int32_t size); // always ends with 0
template <size_t N> void Net_StrCpy(char (&to)[N], const char *from)
{
    Net_StrCpy(to, from, static_cast<int32_t>(N));
}
// Text and numbers into a buffer. Returns the length, which is never more than fits.
int32_t Net_Sprintf(char *buffer, int32_t size, const char *format, ...);
template <size_t N, typename... Args> int32_t Net_Sprintf(char (&buffer)[N], const char *format, Args... args)
{
    return Net_Sprintf(buffer, static_cast<int32_t>(N), format, args...);
}

// Info strings: \key\value\key\value
constexpr int32_t MAX_INFO_STRING = 1024;
constexpr int32_t MAX_BIG_INFO_STRING = 8192;
const char *Info_ValueForKey(const char *info, const char *key); // valid until 4 more calls
void Info_RemoveKey(char *info, const char *key);
void Info_SetValueForKey(char (&info)[MAX_INFO_STRING], const char *key, const char *value);
void Info_SetValueForKey_Big(char (&info)[MAX_BIG_INFO_STRING], const char *key, const char *value);
void Info_Print(const char *info);
// Dvar_InfoString: the dvars with one of the flags
const char *Dvar_InfoString(uint16_t flags);
const char *Dvar_InfoString_Big(uint16_t flags);

// 64-bit ids are sent as 16 hex digits, the low dword first.
uint64_t Net_StringToId(const char *text); // 0 when it is no id
void Net_IdToString(uint64_t id, char (&text)[17]);

} // namespace qos
