#include "net_host.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

NetHost net_host;

void Net_SetHost(const NetHost &host)
{
    static_assert(sizeof(NetHost) % sizeof(void *) == 0);
    void *functions[sizeof(NetHost) / sizeof(void *)];
    memcpy(functions, &host, sizeof(host));
    for (const void *function : functions)
    {
        if (!function)
        {
            fprintf(stderr, "Net_SetHost: a function is missing\n");
            abort();
        }
    }
    net_host = host;
}

void NetDvar::Set(int32_t value) const
{
    char text[16];
    Net_Sprintf(text, "%i", value);
    Set(text);
}

constexpr int32_t MAX_PRINT_LENGTH = 4096;

void Net_Printf(int32_t channel, const char *format, ...)
{
    char text[MAX_PRINT_LENGTH];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    net_host.print(channel, text);
}

void Net_DPrintf(int32_t channel, const char *format, ...)
{
    char text[MAX_PRINT_LENGTH];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    net_host.printDeveloper(channel, text);
}

void Net_PrintWarning(int32_t channel, const char *format, ...)
{
    char text[MAX_PRINT_LENGTH];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    net_host.printWarning(channel, text);
}

void Net_Error(int32_t code, const char *format, ...)
{
    char text[MAX_PRINT_LENGTH];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    net_host.error(code, text);
    abort(); // NetHost::error came back
}

// ---- text ----

int32_t Net_StrICmp(const char *a, const char *b)
{
    return _stricmp(a, b);
}

void Net_StrCpy(char *to, const char *from, int32_t size)
{
    int32_t length = 0;
    for (; length < size - 1 && from[length]; ++length)
        to[length] = from[length];
    to[length] = 0;
}

int32_t Net_Sprintf(char *buffer, int32_t size, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const int32_t length = vsnprintf(buffer, size, format, args);
    va_end(args);
    return length < size ? length : size - 1;
}

NetArgs::NetArgs(const char *text, int32_t maxTokens)
{
    int32_t used = 0;
    const auto put = [&](char c) {
        if (used < MAX_TEXT - 1)
            m_text[used++] = c;
    };
    const auto isSpace = [](char c) { return static_cast<uint8_t>(c) <= ' '; };

    m_text[0] = 0;
    while (m_count < maxTokens && m_count < MAX_TOKENS)
    {
        while (*text && isSpace(*text))
            ++text;
        if (!*text || (text[0] == '/' && text[1] == '/'))
            return;
        if (text[0] == '/' && text[1] == '*')
        {
            const char *end = strstr(text + 2, "*/");
            if (!end)
                return;
            text = end + 2;
            continue;
        }
        if (used == MAX_TEXT - 1)
            return;

        m_offsets[m_count++] = static_cast<uint16_t>(used);
        if (m_count == maxTokens)
        {
            // The last token has the rest of the line.
            while (*text)
                put(*text++);
        }
        else if (*text == '"')
        {
            for (++text; *text && *text != '"'; ++text)
            {
                if (text[0] == '\\' && text[1] == '"')
                    ++text;
                put(*text);
            }
            if (*text)
                ++text;
        }
        else
        {
            while (*text && !isSpace(*text))
                put(*text++);
        }
        m_text[used++] = 0;
    }
}

int32_t NetArgs::Int(int32_t index) const
{
    return atoi((*this)[index]);
}

void NetArgs::Join(int32_t first, char *buffer, int32_t size) const
{
    int32_t length = 0;
    const auto add = [&](const char *text) {
        while (*text && length < size - 1)
            buffer[length++] = *text++;
    };
    for (int32_t i = first; i < m_count; ++i)
    {
        if (i > first)
            add(" ");
        add((*this)[i]);
    }
    buffer[length] = 0;
}

// jb_mp_s: 0x10273DE0
const char *Info_ValueForKey(const char *info, const char *key)
{
    static thread_local char values[4][MAX_BIG_INFO_STRING];
    static thread_local uint32_t valueIndex;

    const size_t keyLength = strlen(key);
    if (*info == '\\')
        ++info;
    while (*info)
    {
        const char *keyEnd = strchr(info, '\\');
        if (!keyEnd)
            return "";
        const char *value = keyEnd + 1;
        const size_t valueLength = strcspn(value, "\\");
        if (static_cast<size_t>(keyEnd - info) == keyLength && !_strnicmp(info, key, keyLength))
        {
            char (&result)[MAX_BIG_INFO_STRING] = values[++valueIndex % 4];
            if (valueLength >= MAX_BIG_INFO_STRING)
                Net_Error(NET_ERR_DROP, "\025Info_ValueForKey: oversize key %d", static_cast<int32_t>(valueLength));
            memcpy(result, value, valueLength);
            result[valueLength] = 0;
            return result;
        }
        info = value + valueLength;
        if (*info)
            ++info;
    }
    return "";
}

void Info_RemoveKey(char *info, const char *key)
{
    const size_t keyLength = strlen(key);
    char *pair = info;
    while (*pair)
    {
        char *name = *pair == '\\' ? pair + 1 : pair;
        char *nameEnd = name + strcspn(name, "\\");
        char *end = *nameEnd ? nameEnd + 1 + strcspn(nameEnd + 1, "\\") : nameEnd;
        if (static_cast<size_t>(nameEnd - name) == keyLength && !strncmp(name, key, keyLength))
        {
            memmove(pair, end, strlen(end) + 1);
            return;
        }
        pair = end;
    }
}

static void SetValueForKey(char *info, int32_t infoSize, const char *key, const char *value)
{
    if (static_cast<int32_t>(strlen(info)) >= infoSize)
    {
        Net_Printf(NET_CHANNEL_SYSTEM, "\025Info_SetValueForKey: oversize infostring");
        return;
    }
    if (strchr(key, '\\'))
    {
        Net_Printf(NET_CHANNEL_SYSTEM, "\025Can't use keys with a \\\nkey: '%s'\nvalue: '%s'", key, value);
        return;
    }
    if (strchr(key, ';'))
    {
        Net_Printf(NET_CHANNEL_SYSTEM, "\025Can't use keys with a semicolon\nkey: '%s'\nvalue: '%s'", key, value);
        return;
    }
    if (strchr(key, '"'))
    {
        Net_Printf(NET_CHANNEL_SYSTEM, "\025Can't use keys with a \"\nkey: '%s'\nvalue: '%s'", key, value);
        return;
    }

    char clean[MAX_BIG_INFO_STRING];
    int32_t cleanLength = 0;
    for (; *value && cleanLength < infoSize - 1; ++value)
    {
        if (*value != '\\' && *value != ';' && *value != '"')
            clean[cleanLength++] = *value;
    }
    clean[cleanLength] = 0;

    Info_RemoveKey(info, key);
    if (!cleanLength)
        return;

    const size_t used = strlen(info);
    const size_t pairLength = strlen(key) + cleanLength + 2;
    if (static_cast<int32_t>(pairLength) >= infoSize)
    {
        Net_Printf(NET_CHANNEL_SYSTEM,
            "\025Info buffer length exceeded, not including key/value pair in response\n");
        return;
    }
    if (static_cast<int32_t>(used + pairLength) >= infoSize)
    {
        Net_Printf(NET_CHANNEL_SYSTEM,
            "\025Info string length exceeded\nkey: '%s'\nvalue: '%s'\nInfo string:\n%s\n", key, clean, info);
        return;
    }
    Net_Sprintf(info + used, infoSize - static_cast<int32_t>(used), "\\%s\\%s", key, clean);
}

// jb_mp_s: 0x102741B0
void Info_SetValueForKey(char (&info)[MAX_INFO_STRING], const char *key, const char *value)
{
    SetValueForKey(info, MAX_INFO_STRING, key, value);
}

// jb_mp_s: 0x102747E0
void Info_SetValueForKey_Big(char (&info)[MAX_BIG_INFO_STRING], const char *key, const char *value)
{
    SetValueForKey(info, MAX_BIG_INFO_STRING, key, value);
}

// jb_mp_s: 0x10273B80
void Info_Print(const char *info)
{
    if (*info == '\\')
        ++info;
    while (*info)
    {
        const char *keyEnd = info + strcspn(info, "\\");
        if (!*keyEnd)
        {
            Net_Printf(NET_CHANNEL_DONTFILTER, "%-20.*sMISSING VALUE\n", static_cast<int32_t>(keyEnd - info), info);
            return;
        }
        const char *value = keyEnd + 1;
        const int32_t valueLength = static_cast<int32_t>(strcspn(value, "\\"));
        Net_Printf(NET_CHANNEL_DONTFILTER, "%-20.*s%.*s\n", static_cast<int32_t>(keyEnd - info), info, valueLength,
            value);
        info = value + valueLength;
        if (*info)
            ++info;
    }
}

static char s_info[MAX_INFO_STRING];
static char s_bigInfo[MAX_BIG_INFO_STRING];

const char *Dvar_InfoString(uint16_t flags)
{
    s_info[0] = 0;
    net_host.visitDvars(flags, [](const char *name, const char *value) { Info_SetValueForKey(s_info, name, value); });
    return s_info;
}

// jb_mp_s: 0x103EE6B0
const char *Dvar_InfoString_Big(uint16_t flags)
{
    s_bigInfo[0] = 0;
    net_host.visitDvars(
        flags, [](const char *name, const char *value) { Info_SetValueForKey_Big(s_bigInfo, name, value); });
    return s_bigInfo;
}

// jb_mp_s: 0x103F2290
uint64_t Net_StringToId(const char *text)
{
    uint32_t low = 0;
    uint32_t high = 0;
    if (sscanf_s(text, "%8x%8x", &low, &high) != 2)
        return 0;
    return low | static_cast<uint64_t>(high) << 32;
}

void Net_IdToString(uint64_t id, char (&text)[17])
{
    Net_Sprintf(text, "%08x%08x", static_cast<uint32_t>(id), static_cast<uint32_t>(id >> 32));
}

} // namespace qos
