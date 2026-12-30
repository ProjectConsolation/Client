#include <memory>
#include <universal/q_shared.h>
#include "q_shared.h"

#include "../qcommon/qcommon.h"
#include <qcommon/threads.h>


#include <string.h>

#include <setjmp.h>


void I_strncat(char* dest, int size, const char* src)
{
    int destLen;

    iassert(size != sizeof(char*));
    destLen = strlen(dest);

    if (destLen + (int)strlen(src) >= size)
        Com_Error(ERR_FATAL, "\x15I_strncat: already overflowed");

    I_strncpyz(&dest[destLen], src, size - destLen);
}

void I_strncpyz(char* dest, const char* src, int destsize)
{
    iassert(src);
    iassert(dest);
    iassert(destsize >= 1);

    strncpy(dest, src, destsize - 1);
    dest[destsize - 1] = 0;
}

int I_stricmp(const char* s0, const char* s1)
{
    iassert(s0);
    iassert(s1);

    return I_strnicmp(s0, s1, 0x7FFFFFFF);
}

const char *__cdecl I_stristr(const char *s0, const char *substr)
{
    int s0Char;
    int substrChar;

    iassert(s0);
    iassert(substr);

    for (s0Char = 0; s0[s0Char]; ++s0Char)
    {
        substrChar = -1;
        do
        {
            if (!substr[++substrChar])
                return &s0[s0Char];
        } while (tolower(s0[substrChar + s0Char]) == tolower(substr[substrChar]));
    }

    return 0;
}

int I_strnicmp(const char* s0, const char* s1, int n)
{
    int c1;
    int c0;

    do
    {
        c0 = *(uint8_t*)s0;
        c1 = *(uint8_t*)s1;
        ++s0;
        ++s1;
        if (!n--)
            return 0;
        if (c0 != c1)
        {
            if (I_isupper(c0))
                c0 += 32;
            if (I_isupper(c1))
                c1 += 32;
            if (c0 != c1)
                return c0 < c1 ? -1 : 1;
        }
    } while (c0);
    return 0;
}

bool I_islower(int c)
{
    return c >= 'a' && c <= 'z';
}
bool I_isupper(int c)
{
    return c >= 'A' && c <= 'Z';
}

int I_iscsym(int c)
{
    if (c >= 'a' && c <= 'z')
        return 1;
    if (c >= 'A' && c <= 'Z')
        return 1;
    if (c >= '0' && c <= '9')
        return 1;
    if (c == '_')
        return 1;
    return 0;
}

char* QDECL va(const char* format, ...) {
    va_list		argptr;
    va_info_t  *info;
    char       *buf;
    int         len;

    va_start(argptr, format);
    info = (va_info_t *)Sys_GetValue(1);
    const int index = info->index;
    info->index = (index + 1) % 2;
    buf = info->va_string[index];

    len = _vsnprintf(buf, 1024, format, argptr);
    va_end(argptr);

    buf[1023] = 0;
    if (len < 0 || len >= 1024)
        Com_Error(ERR_DROP, "\x15" "Attempted to overrun string in call to va()");

    return buf;
}

va_info_t va_info[THREAD_CONTEXT_COUNT];
jmp_buf g_com_error[THREAD_CONTEXT_COUNT];
TraceThreadInfo g_traceThreadInfo[THREAD_CONTEXT_COUNT];

static char value1[3][2][8192];

const char *__cdecl Com_GetFilenameSubString(const char *pathname)
{
    const char *last;

    last = pathname;
    while (*pathname)
    {
        if (*pathname == 47 || *pathname == 92)
            last = pathname + 1;
        ++pathname;
    }
    return last;
}

void __cdecl Com_DefaultExtension(char *path, uint32_t maxSize, const char *extension)
{
    char *src;
    char oldPath[64];

    for (src = &path[strlen(path) - 1]; *src != 47 && src != path; --src)
    {
        if (*src == 46)
            return;
    }
    I_strncpyz(oldPath, path, 64);
    Com_sprintf(path, maxSize, "%s%s", oldPath, extension);
}

__int16 __cdecl ShortNoSwap(__int16 l)
{
    return l;
}

__declspec(noinline) int __cdecl LongSwap(int l)
{
    const uint8_t b1 = l & 255;
    const uint8_t b2 = (l >> 8) & 255;
    const uint8_t b3 = (l >> 16) & 255;
    const uint8_t b4 = (l >> 24) & 255;
    return ((int)b1 << 24) + ((int)b2 << 16) + ((int)b3 << 8) + b4;
}

__declspec(noinline) unsigned __int64 __cdecl Long64Swap(unsigned __int64 l)
{

    unsigned __int64 swapped = (uint8_t)l;
    swapped = (swapped << 8) + (uint8_t)(l >> 8);
    swapped = (swapped << 8) + (uint8_t)(l >> 16);
    swapped = (swapped << 8) + (uint8_t)(l >> 24);
    swapped = (swapped << 8) + (uint8_t)(l >> 32);
    swapped = (swapped << 8) + (uint8_t)(l >> 40);
    swapped = (swapped << 8) + (uint8_t)(l >> 48);
    swapped = (swapped << 8) + (uint8_t)(l >> 56);
    return swapped;
}

__declspec(noinline) unsigned __int64 __cdecl Long64NoSwap(unsigned __int64 ll)
{
    return ll;
}

float __cdecl FloatReadSwap(int n)
{
    FloatReadSwap_union dat2;

    dat2.b[0] = (uint8_t)((uint32_t)n >> 24);
    dat2.b[1] = (uint8_t)((uint32_t)n >> 16);
    dat2.b[2] = (uint8_t)((uint32_t)n >> 8);
    dat2.b[3] = (uint8_t)n;
    return dat2.f;
}

float __cdecl FloatReadNoSwap(int n)
{
    return *(float *)&n;
}

int __cdecl FloatWriteSwap(float f)
{
    FloatWriteSwap_union dat;
    FloatWriteSwap_union dat2;

    dat.f = f;
    dat2.b[0] = dat.b[3];
    dat2.b[1] = dat.b[2];
    dat2.b[2] = dat.b[1];
    dat2.b[3] = dat.b[0];
    return dat2.n;
}

int __cdecl FloatWriteNoSwap(float f)
{
    return *(int *)&f;
}

__int16(__cdecl *_BigShort)(__int16);
__int16(__cdecl *_LittleShort)(__int16);
int(__cdecl *_BigLong)(int);
int(__cdecl *_LittleLong)(int);
unsigned __int64(__cdecl *_BigLong64)(unsigned __int64);
unsigned __int64(__cdecl *_LittleLong64)(unsigned __int64);
float(__cdecl *LittleFloatRead)(int);
int(__cdecl *LittleFloatWrite)(float);

void __cdecl Swap_Init()
{
    uint8_t swaptest[2] = { 1, 0 };

    if (*(int16_t *)swaptest == 1)
    {
        _BigShort = ShortSwap;
        _LittleShort = ShortNoSwap;
        _BigLong = LongSwap;
        _LittleLong = (int(__cdecl *)(int))LongNoSwap;
        _BigLong64 = Long64Swap;
        _LittleLong64 = Long64NoSwap;
        LittleFloatRead = FloatReadNoSwap;
        LittleFloatWrite = FloatWriteNoSwap;
    }
    else
    {
        _BigShort = ShortNoSwap;
        _LittleShort = ShortSwap;
        _BigLong = (int(__cdecl *)(int))LongNoSwap;
        _LittleLong = LongSwap;
        _BigLong64 = Long64NoSwap;
        _LittleLong64 = Long64Swap;
        LittleFloatRead = FloatReadSwap;
        LittleFloatWrite = FloatWriteSwap;
    }
}

int __cdecl I_stricmpwild(const char *wild, const char *s)
{
    char charWild;
    int delta;
    char charRef;

    if (!wild)
        MyAssertHandler(".\\universal\\q_shared.cpp", 661, 0, "%s", "wild");
    if (!s)
        MyAssertHandler(".\\universal\\q_shared.cpp", 662, 0, "%s", "s");
    do
    {
        charWild = *wild++;
        if (charWild == 42)
        {
            if (!*wild)
                return 0;
            if (*s && !I_stricmpwild(wild - 1, s + 1))
                return 0;
        }
        else
        {
            charRef = *s++;
            if (charWild != charRef && charWild != 63)
            {
                delta = tolower(charWild) - tolower(charRef);
                if (delta)
                    return delta < 0 ? -1 : 1;
            }
        }
    } while (charWild);
    return 0;
}

char *__cdecl I_strlwr(char *s)
{
    char *iter;

    for (iter = s; *iter; ++iter)
    {
        if (I_isupper(*iter))
            *iter += 32;
    }
    return s;
}

int Com_sprintf(char *dest, int size, const char *fmt, ...)
{
    int result;
    va_list va;

    va_start(va, fmt);
    result = _vsnprintf(dest, size, fmt, va);
    va_end(va);
    if (size > 0)
        dest[size - 1] = 0;
    return result >= size ? -1 : result;
}

bool __cdecl CanKeepStringPointer(const char *string)
{
    va_info_t *info;

    info = (va_info_t *)Sys_GetValue(1);
    return string < (char *)info || string > &info->va_string[1][1023];
}

void __cdecl Com_InitThreadData(int threadContext)
{
    Sys_SetValue(1, &va_info[threadContext]);
    Sys_SetValue(2, &g_com_error[threadContext]);
    Sys_SetValue(3, &g_traceThreadInfo[threadContext]);
}

// For a thread without a context. Nothing catches a Com_Error there: its jump buffer is never set.
void Com_InitOwnThreadData()
{
    struct ThreadData
    {
        va_info_t va;
        jmp_buf error;
        TraceThreadInfo trace;
    };
    static thread_local std::unique_ptr<ThreadData> data;
    data = std::make_unique<ThreadData>();
    Sys_SetValue(1, &data->va);
    Sys_SetValue(2, &data->error);
    Sys_SetValue(3, &data->trace);
}

