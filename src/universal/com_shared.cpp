#include <universal/q_shared.h>
#include "q_shared.h"

#include <string.h>
#include <qcommon/qcommon.h>

char __cdecl Com_Filter(const char *filter, char *name, int casesensitive)
{
    char buf[1024];
    const char *ptr;
    int i;
    int found;

    while (*filter)
    {
        if (*filter == 42)
        {
            ++filter;
            i = 0;
            while (*filter && *filter != 42 && *filter != 63)
                buf[i++] = *filter++;
            buf[i] = 0;
            if (&buf[strlen(buf) + 1] != &buf[1])
            {
                if (casesensitive)
                {
                    ptr = I_stristr(name, buf);
                }
                else
                {
                    ptr = strstr((char*)name, (char*)buf);
                }
                if (!ptr)
                    return 0;
                name = (char *)&ptr[strlen(buf)];
            }
        }
        else if (*filter == 63)
        {
            ++filter;
            ++name;
        }
        else if (*filter == 91 && filter[1] == 91)
        {
            ++filter;
        }
        else if (*filter == 91)
        {
            ++filter;
            found = 0;
            while (*filter && !found && (*filter != 93 || filter[1] == 93))
            {
                if (filter[1] == 45 && filter[2] && (filter[2] != 93 || filter[3] == 93))
                {
                    if (casesensitive)
                    {
                        if (*name >= *filter && *name <= filter[2])
                            found = 1;
                    }
                    else
                    {
                        if (toupper(*name) >= toupper(*filter))
                        {
                            if (toupper(*name) <= toupper(filter[2]))
                                found = 1;
                        }
                    }
                    filter += 3;
                }
                else
                {
                    if (casesensitive)
                    {
                        if (*filter == *name)
                            found = 1;
                    }
                    else
                    {
                        if (toupper(*filter) == toupper(*name))
                            found = 1;
                    }
                    ++filter;
                }
            }
            if (!found)
                return 0;
            while (*filter && (*filter != 93 || filter[1] == 93))
                ++filter;
            ++filter;
            ++name;
        }
        else
        {
            if (casesensitive)
            {
                if (*filter != *name)
                    return 0;
            }
            else
            {
                if (toupper(*filter) != toupper(*name))
                    return 0;
            }
            ++filter;
            ++name;
        }
    }
    return 1;
}

char __cdecl Com_FilterPath(const char *filter, const char *name, int casesensitive)
{
    char new_filter[64];
    char new_name[64];
    int i;

    for (i = 0; i < 63 && filter[i]; ++i)
    {
        if (filter[i] == 92 || filter[i] == 58)
            new_filter[i] = 47;
        else
            new_filter[i] = filter[i];
    }
    new_filter[i] = 0;
    for (i = 0; i < 63 && name[i]; ++i)
    {
        if (name[i] == 92 || name[i] == 58)
            new_name[i] = 47;
        else
            new_name[i] = name[i];
    }
    new_name[i] = 0;
    return Com_Filter(new_filter, new_name, casesensitive);
}

static void __cdecl Com_Prefetch(const char *s, signed int bytes)
{
    signed int v3;
    uint32_t i;

    v3 = bytes;
    if (bytes > 4096)
        v3 = 4096;
    for (i = (uint32_t)(v3 + 31) >> 5; i; --i)
        s += 32;
}

__declspec(noinline) void __cdecl Com_Memcpy(void *dest_p, const void *src_p, const size_t count)
{
    char *dest = (char *)dest_p;
    const char *src = (const char *)src_p;

    iassert(src || !count);
    iassert(dest || !count);

#if 0

    int v3;
    char *v4;
    const char *v5;
    signed int v6;
    int v7;
    int v8;
    int v9;
    int v10;
    bool v11;
    int v12;

    Com_Prefetch(src, count);
    v3 = count;
    if (count)
    {
        v4 = dest;
        v5 = src;
        if (count < 32)
            goto padding_0;
        v6 = (count & 0xFFFFFFE0) - 32;
        do
        {
            v7 = *(uint32_t *)&src[v6 + 4];
            *(uint32_t *)&dest[v6] = *(uint32_t *)&src[v6];
            *(uint32_t *)&dest[v6 + 4] = v7;
            v8 = *(uint32_t *)&src[v6 + 12];
            *(uint32_t *)&dest[v6 + 8] = *(uint32_t *)&src[v6 + 8];
            *(uint32_t *)&dest[v6 + 12] = v8;
            v9 = *(uint32_t *)&src[v6 + 20];
            *(uint32_t *)&dest[v6 + 16] = *(uint32_t *)&src[v6 + 16];
            *(uint32_t *)&dest[v6 + 20] = v9;
            v10 = *(uint32_t *)&src[v6 + 28];
            *(uint32_t *)&dest[v6 + 24] = *(uint32_t *)&src[v6 + 24];
            *(uint32_t *)&dest[v6 + 28] = v10;
            v11 = v6 < 32;
            v6 -= 32;
        } while (!v11);
        v5 = &src[count & 0xFFFFFFE0];
        v4 = &dest[count & 0xFFFFFFE0];
        v3 = count & 0x1F;
        if ((count & 0x1F) != 0)
        {
        padding_0:
            if (v3 >= 16)
            {
                *(uint32_t *)v4 = *(uint32_t *)v5;
                *((uint32_t *)v4 + 1) = *((uint32_t *)v5 + 1);
                *((uint32_t *)v4 + 2) = *((uint32_t *)v5 + 2);
                *((uint32_t *)v4 + 3) = *((uint32_t *)v5 + 3);
                v3 -= 16;
                v5 += 16;
                v4 += 16;
            }
            if (v3 >= 8)
            {
                *(uint32_t *)v4 = *(uint32_t *)v5;
                v3 -= 8;
                *((uint32_t *)v4 + 1) = *((uint32_t *)v5 + 1);
                v5 += 8;
                v4 += 8;
            }
            if (v3 >= 4)
            {
                v12 = *(uint32_t *)v5;
                v5 += 4;
                v3 -= 4;
                *(uint32_t *)v4 = v12;
                v4 += 4;
            }
            if (v3 < 2)
            {
                if (v3 >= 1)
                    *v4 = *v5;
            }
            else
            {
                *(_WORD *)v4 = *(_WORD *)v5;
                if (v3 >= 3)
                    v4[2] = v5[2];
            }
        }
    }
#else
    memcpy(dest_p, src_p, count);
#endif
}

void __cdecl Com_Memset(void *dest_p, const int val, const size_t count)
{
    iassert(dest_p || !count);
    memset(dest_p, val, count);
}
