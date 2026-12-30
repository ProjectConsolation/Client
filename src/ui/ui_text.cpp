// Text, dvar and local variable helpers of the menus.

#include "ui_local.h"

#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace qos
{

UiImports uii{};
void (*g_uiReport)(UiReportKind kind, const char *text) = nullptr;

bool UI_SetImports(const UiImports &imports)
{
    void *functions[sizeof(UiImports) / sizeof(void *)];
    memcpy(functions, &imports, sizeof(functions));
    for (size_t i = 0; i < sizeof(functions) / sizeof(functions[0]); ++i)
    {
        if (functions[i])
            continue;
        if (imports.sys.error)
        {
            char text[96];
            snprintf(text, sizeof(text), "UI_SetImports: function %u of the table is missing", (uint32_t)i);
            imports.sys.error(UI_ERR_FATAL, text);
        }
        return false;
    }
    uii = imports;
    return true;
}

void UI_Report(UiReportKind kind, const char *fmt, ...)
{
    if (!g_uiReport)
        return;
    char text[1200];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    g_uiReport(kind, text);
}

// ---- Output ----

static constexpr size_t MAX_MESSAGE = 8192;

void UI_Printf(int32_t channel, const char *fmt, ...)
{
    char text[MAX_MESSAGE];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    uii.sys.print(channel, text);
}

void UI_PrintWarning(int32_t channel, const char *fmt, ...)
{
    char text[MAX_MESSAGE];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    uii.sys.printWarning(channel, text);
}

// The DLL's Com_PrintError (0x103F63E0) is empty in the retail build. The texts are its own.
void UI_PrintError(const char *fmt, ...)
{
    char text[MAX_MESSAGE];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    uii.sys.printError(text);
}

void UI_Error(int32_t code, const char *fmt, ...)
{
    char text[MAX_MESSAGE];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    uii.sys.error(code, text);
}

const char *va_ui(const char *fmt, ...)
{
    static char buffers[8][2048];
    static uint32_t index;
    char *text = buffers[index++ % 8];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(buffers[0]), fmt, args);
    va_end(args);
    return text;
}

// ---- Strings ----

void UI_StringCopy(char *dest, const char *src, size_t size)
{
    size_t length = 0;
    while (length + 1 < size && src[length])
        ++length;
    memmove(dest, src, length);
    dest[length] = 0;
}

void UI_StringAppend(char *dest, size_t size, const char *src)
{
    const size_t length = strlen(dest);
    if (length >= size)
        UI_Error(UI_ERR_FATAL, "\x15I_strncat: already overflowed");
    else
        UI_StringCopy(dest + length, src, size - length);
}

int32_t UI_StringCompareN(const char *a, const char *b, int32_t count)
{
    if (!a || !b)
        return a == b ? 0 : a ? 1 : -1;
    for (; count > 0; --count, ++a, ++b)
    {
        const int32_t ca = tolower((uint8_t)*a);
        const int32_t cb = tolower((uint8_t)*b);
        if (ca != cb)
            return ca < cb ? -1 : 1;
        if (!ca)
            return 0;
    }
    return 0;
}

int32_t UI_StringCompare(const char *a, const char *b)
{
    return UI_StringCompareN(a, b, INT32_MAX);
}

bool UI_StringEqual(const char *a, const char *b)
{
    return UI_StringCompare(a, b) == 0;
}

int32_t UI_RoundToInt(float value)
{
    return (int32_t)std::nearbyint((double)value + 9.313225746154785e-10);
}

// ---- Parsing ----

static const char *SkipWhitespace(const char *data, bool *hasNewLines)
{
    int32_t c;
    while ((c = (int8_t)*data) <= ' ')
    {
        if (!c)
            return nullptr;
        if (c == '\n')
            *hasNewLines = true;
        ++data;
    }
    return data;
}

static bool IsDigit(int32_t c)
{
    return c >= '0' && c <= '9';
}

static bool IsWordStart(int32_t c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '/' || c == '\\';
}

static bool IsWordChar(int32_t c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || IsDigit(c);
}

// jb_mp_s: 0x102665B0, with the settings of a new parse session
const char *Com_ParseToken(const char **data, bool allowLineBreaks, char (&token)[UI_MAX_TOKEN])
{
    static const char *const punctuation[] = { "+=", "-=", "*=", "/=", "&=", "|=", "++", "--", "&&", "||", "<=", ">=",
        "==", "!=" };

    token[0] = 0;
    if (!*data)
        return token;
    bool hasNewLines = false;
    const char *text = SkipWhitespace(*data, &hasNewLines);
    for (;;)
    {
        if (!text)
        {
            *data = nullptr;
            return token;
        }
        if (hasNewLines && !allowLineBreaks)
            return token;
        if (text[0] == '/' && text[1] == '/')
        {
            while (*text && *text != '\n')
                ++text;
        }
        else if (text[0] == '/' && text[1] == '*')
        {
            while (*text && (text[0] != '*' || text[1] != '/'))
                ++text;
            if (*text)
                text += 2;
        }
        else
        {
            break;
        }
        text = SkipWhitespace(text, &hasNewLines);
    }

    size_t length = 0;
    const auto add = [&](char c) {
        if (length < UI_MAX_TOKEN - 1)
            token[length++] = c;
    };

    if (*text == '"')
    {
        ++text;
        for (;;)
        {
            char c = *text++;
            if (c == '\\' && (*text == '"' || *text == '\\'))
            {
                add(*text++);
                continue;
            }
            if (c == '"' || !c)
                break;
            add(c);
        }
        // Like the DLL, an open quote leaves the position behind the end of the text; stop there instead.
        if (!text[-1])
            --text;
    }
    else if (IsDigit(*text) || (*text == '.' && IsDigit(text[1])))
    {
        while (IsDigit(*text) || *text == '.')
            add(*text++);
        if (*text == 'e' || *text == 'E')
        {
            add(*text++);
            if (*text == '-' || *text == '+')
                add(*text++);
            do
                add(*text++);
            while (IsDigit(*text));
        }
    }
    else if (IsWordStart(*text))
    {
        do
            add(*text++);
        while (IsWordChar(*text));
    }
    else
    {
        for (const char *punct : punctuation)
        {
            if (text[0] == punct[0] && text[1] == punct[1])
            {
                add(*text++);
                break;
            }
        }
        add(*text++);
    }
    token[length] = 0;
    *data = text;
    return token;
}

// jb_mp_s: 0x102CEC80
bool String_Parse(const char **args, char *out, int32_t size)
{
    char token[UI_MAX_TOKEN];
    Com_ParseToken(args, false, token);
    if (!*args)
        return false;
    if (token[0] == '@')
    {
        if (const char *text = uii.sys.localize(token + 1))
        {
            UI_StringCopy(out, text, size);
            return true;
        }
        if (UI_DvarBool("loc_warnings"))
        {
            if (UI_DvarBool("loc_warningsAsErrors"))
                UI_Error(UI_ERR_LOCALIZATION, "Could not translate menu string reference %s", token);
            else
                UI_PrintWarning(UI_CHANNEL_UI, "WARNING: Could not translate menu string reference %s\n", token);
        }
    }
    UI_StringCopy(out, token, size);
    return true;
}

// jb_mp_s: 0x102CC470
bool Int_Parse(const char **args, int32_t *value)
{
    char token[UI_MAX_TOKEN];
    Com_ParseToken(args, false, token);
    if (!token[0])
        return false;
    *value = atoi(token);
    return true;
}

// jb_mp_s: 0x102CE170
bool Color_Parse(const char **args, float *color)
{
    for (int32_t i = 0; i < 4; ++i)
    {
        char token[UI_MAX_TOKEN];
        Com_ParseToken(args, false, token);
        if (!token[0])
            return false;
        color[i] = (float)atof(token);
    }
    return true;
}

// ---- Localized text ----

// jb_mp_s: 0x102DA9B0
const char *UI_SafeTranslateString(const char *reference)
{
    static char text[1024];
    if (*reference == 0x15) // marked as not localized
    {
        ++reference;
    }
    else if (const char *translated = uii.sys.localize(reference))
    {
        return translated;
    }
    if (!UI_DvarBool("loc_warnings"))
    {
        UI_StringCopy(text, reference, sizeof(text));
        return text;
    }
    if (UI_DvarBool("loc_warningsAsErrors"))
        UI_Error(UI_ERR_LOCALIZATION, "Could not translate string \"%s\"", reference);
    else
        UI_PrintWarning(UI_CHANNEL_UI, "WARNING: Could not translate string \"%s\"\n", reference);
    UI_StringCopy(text, "^1UNLOCALIZED(^7", sizeof(text));
    UI_StringAppend(text, sizeof(text), reference);
    UI_StringAppend(text, sizeof(text), "^1)^7");
    return text;
}

// jb_mp_s: 0x102D9220, for one argument
const char *UI_ReplaceConversionString(const char *source, const char *value)
{
    static char text[1024];
    if (!strstr(source, "&&"))
    {
        UI_StringCopy(text, source, sizeof(text));
        return text;
    }
    size_t length = 0;
    while (*source && length < sizeof(text) - 1)
    {
        if (source[0] != '&' || source[1] != '&' || !isdigit((uint8_t)source[2]))
        {
            text[length++] = *source++;
            continue;
        }
        // The argument numbers start at 1. The callers of the DLL give one value for "&&1".
        if (source[2] == '1')
            for (const char *c = value; *c && length < sizeof(text) - 1; ++c)
                text[length++] = *c;
        source += 3;
    }
    text[length] = 0;
    return text;
}

// jb_mp_s: 0x102D9400
const char *UI_ReplaceConversionInt(const char *source, int32_t value)
{
    char text[32];
    snprintf(text, sizeof(text), "%d", value);
    return UI_ReplaceConversionString(source, text);
}

// ---- Key names ----

// jb_mp_s: 0x10318B10. The first two keys, by number.
int32_t Key_GetCommandAssignment(int32_t localClientNum, const char *command, int32_t (&keys)[2])
{
    keys[0] = -1;
    keys[1] = -1;
    int32_t count = 0;
    command = uii.key.commandForDevice(command);
    for (int32_t key = 0; key < 256 && count < 2; ++key)
    {
        if (!uii.key.showsKey(key))
            continue;
        const char *binding = uii.key.getBinding(localClientNum, key);
        if (binding && UI_StringEqual(binding, command))
            keys[count++] = key;
    }
    return count;
}

// SUQOS: DEVIATION - the name of a gamepad's button is a picture: it has no translation and keeps its colours.
static bool IsKeyPicture(const char *name)
{
    return name[0] == '^' && name[1] == 1;
}

static const char *TranslateKeyName(const char *name)
{
    const char *const text = IsKeyPicture(name) ? nullptr : uii.sys.localize(name);
    return text ? text : name;
}

// jb_mp_s: 0x102CED30. out has 256 characters. colored: the keys in green ("^2").
int32_t UI_GetKeyBindingLocalizedString(int32_t localClientNum, const char *command, char *out, bool colored)
{
    int32_t keys[2];
    const int32_t count = Key_GetCommandAssignment(localClientNum, command, keys);
    if (count < 2)
    {
        const char *text;
        if (!count)
        {
            text = UI_SafeTranslateString("KEY_UNBOUND");
        }
        else
        {
            text = TranslateKeyName(uii.key.keyName(keys[0]));
        }
        if (colored)
            snprintf(out, 256, "%s%s%s", IsKeyPicture(text) ? "^7" : "^2", text, "^7");
        else
            UI_StringCopy(out, text, 256);
        return count;
    }
    char names[2][128];
    for (int32_t i = 0; i < 2; ++i)
    {
        UI_StringCopy(names[i], TranslateKeyName(uii.key.keyName(keys[i])), sizeof(names[i]));
    }
    const char *separator = UI_SafeTranslateString("KEY_OR");
    if (colored)
        snprintf(out, 256, "%s%s%s %s %s%s%s", IsKeyPicture(names[0]) ? "^7" : "^2", names[0], "^7", separator,
            IsKeyPicture(names[1]) ? "^7" : "^2", names[1], "^7");
    else
        snprintf(out, 256, "%s %s %s", names[0], separator, names[1]);
    return count;
}

// ---- Dvars ----

int32_t UI_DvarInt(const char *name)
{
    return (int32_t)uii.dvar.getNumber(name);
}

bool UI_DvarBool(const char *name)
{
    return UI_DvarInt(name) != 0;
}

float UI_DvarFloat(const char *name)
{
    return (float)uii.dvar.getNumber(name);
}

void UI_DvarSetInt(const char *name, int32_t value)
{
    uii.dvar.set(name, va_ui("%i", value));
}

void UI_DvarColor(const char *name, float *color)
{
    const char *text = uii.dvar.getString(name);
    for (int32_t i = 0; i < 4; ++i)
    {
        char *end;
        color[i] = strtof(text, &end);
        if (end == text)
            color[i] = 1.0f;
        text = end;
    }
}

// ---- Local variables ----

// jb_mp_s: 0x10113390
static uint8_t UILocalVar_HashName(const char *name)
{
    int16_t hash = 0;
    for (int32_t i = 0; name[i]; ++i)
        hash = (int16_t)(hash + (int16_t)(name[i] * (int16_t)(119 + i)));
    return (uint8_t)(hash + (hash >> 8));
}

// jb_mp_s: 0x102CBD10. Where the name is, or belongs. In a full table that is its first slot, which gets replaced.
static bool UILocalVar_FindLocation(const UILocalVarContext *context, const char *name, int32_t *location)
{
    const uint8_t start = UILocalVar_HashName(name);
    uint8_t slot = start;
    do
    {
        const char *slotName = context->table[slot].name;
        *location = slot;
        if (!slotName)
            return false;
        if (!strcmp(slotName, name))
            return true;
        slot = (uint8_t)(slot + 1);
    } while (slot != start);
    *location = start;
    return false;
}

static char *CopyString(const char *text)
{
    const size_t size = strlen(text) + 1;
    char *copy = (char *)malloc(size);
    if (!copy)
    {
        UI_Error(UI_ERR_FATAL, "UI: out of memory");
        return nullptr;
    }
    memcpy(copy, text, size);
    return copy;
}

static void UILocalVar_FreeValue(UILocalVar *var)
{
    if (var->type == VAL_STRING)
        free((void *)var->u.string);
    var->type = VAL_INT;
    var->u.string = nullptr;
}

UILocalVar *UILocalVar_Find(UILocalVarContext *context, const char *name)
{
    int32_t location;
    return UILocalVar_FindLocation(context, name, &location) ? &context->table[location] : nullptr;
}

// jb_mp_s: 0x102CBDB0
UILocalVar *UILocalVar_FindOrCreate(UILocalVarContext *context, const char *name)
{
    int32_t location;
    if (UILocalVar_FindLocation(context, name, &location))
        return &context->table[location];
    UILocalVar *var = &context->table[location];
    if (var->name)
    {
        UILocalVar_FreeValue(var);
        free((void *)var->name);
    }
    var->name = CopyString(name);
    var->type = VAL_INT;
    var->u.string = nullptr;
    return var;
}

// jb_mp_s: 0x102CBCB0
bool UILocalVar_GetBool(const UILocalVar *var)
{
    if (var->type == VAL_INT)
        return var->u.integer != 0;
    if (var->type == VAL_FLOAT)
        return var->u.value != 0.0f;
    return atoi(var->u.string) != 0;
}

int32_t UILocalVar_GetInt(const UILocalVar *var)
{
    if (var->type == VAL_INT)
        return var->u.integer;
    if (var->type == VAL_FLOAT)
        return (int32_t)var->u.value;
    return atoi(var->u.string);
}

float UILocalVar_GetFloat(const UILocalVar *var)
{
    if (var->type == VAL_INT)
        return (float)var->u.integer;
    if (var->type == VAL_FLOAT)
        return var->u.value;
    return (float)atof(var->u.string);
}

// jb_mp_s: 0x102CBBF0
const char *UILocalVar_GetString(const UILocalVar *var, char *buffer, size_t size)
{
    if (var->type == VAL_STRING)
        return var->u.string;
    if (var->type == VAL_INT)
        snprintf(buffer, size, "%d", var->u.integer);
    else
        snprintf(buffer, size, "%g", var->u.value);
    return buffer;
}

// jb_mp_s: 0x102CBF60
void UILocalVar_SetBool(UILocalVar *var, bool value)
{
    UILocalVar_SetInt(var, value);
}

// jb_mp_s: 0x102CBF20
void UILocalVar_SetInt(UILocalVar *var, int32_t value)
{
    UILocalVar_FreeValue(var);
    var->u.integer = value;
}

// jb_mp_s: 0x102CBEE0
void UILocalVar_SetFloat(UILocalVar *var, float value)
{
    UILocalVar_FreeValue(var);
    var->type = VAL_FLOAT;
    var->u.value = value;
}

// jb_mp_s: 0x102CBE60
void UILocalVar_SetString(UILocalVar *var, const char *value)
{
    char *copy = CopyString(value); // first, value can be the old string
    UILocalVar_FreeValue(var);
    var->type = VAL_STRING;
    var->u.string = copy;
}

// jb_mp_s: 0x102CBFA0
void UILocalVar_Shutdown(UILocalVarContext *context)
{
    for (UILocalVar &var : context->table)
    {
        if (!var.name)
            continue;
        UILocalVar_FreeValue(&var);
        free((void *)var.name);
    }
    memset(context, 0, sizeof(*context));
}

} // namespace qos
