#include <universal/q_shared.h>
#include "q_parse.h"
#include <math.h>
#include <stdlib.h>
#include <qcommon/qcommon.h>
#include <qcommon/threads.h>

static const char *__cdecl SkipWhitespace(const char *data, int *hasNewLines);

static parseInfo_t *__cdecl Com_ParseExt(const char **data_p, int allowLineBreaks);

static parseInfo_t *__cdecl Com_ParseCSV(const char **data_p, int allowLineBreaks);

static void __cdecl Com_InitParseInfo(parseInfo_t *pi);

static ParseThreadInfo *__cdecl Com_GetParseThreadInfo();

ParseThreadInfo g_parse[4];

void __cdecl Com_InitParse()
{
    uint32_t i;

    for (i = 0; i < 4; ++i)
        Com_InitParseInfo(g_parse[i].parseInfo);
}

static void __cdecl Com_InitParseInfo(parseInfo_t *pi)
{
    pi->lines = 1;
    pi->ungetToken = 0;
    pi->spaceDelimited = 1;
    pi->keepStringQuotes = 0;
    pi->csv = 0;
    pi->negativeNumbers = 0;
    pi->errorPrefix = "";
    pi->warningPrefix = "";
    pi->backup_lines = 0;
    pi->backup_text = 0;
}

void __cdecl Com_BeginParseSession(const char *filename)
{
    parseInfo_t *pi;
    ParseThreadInfo *parse;
    int i;

    parse = Com_GetParseThreadInfo();
    if (parse->parseInfoNum == 15)
    {
        Com_Printf(CON_CHANNEL_PARSERSCRIPT, "Already parsing:\n");
        for (i = 0; i < parse->parseInfoNum; ++i)
            Com_Printf(CON_CHANNEL_PARSERSCRIPT, "%i. %s\n", i, parse->parseInfo[i].parseFile);
        Com_Error(ERR_FATAL, "\x15" "Com_BeginParseSession: session overflow trying to parse %s\n", filename);
    }
    pi = &parse->parseInfo[++parse->parseInfoNum];
    Com_InitParseInfo(pi);
    pi->parseFile = filename;
}

static ParseThreadInfo *__cdecl Com_GetParseThreadInfo()
{
    if (Sys_IsMainThread())
        return &g_parse[0];
    if (Sys_IsRenderThread())
        return &g_parse[1];
    if (Sys_IsServerThread())
        return &g_parse[2];
    if (Sys_IsDatabaseThread())
        return &g_parse[3];
    return 0;
}

void __cdecl Com_EndParseSession()
{
    ParseThreadInfo *parse;

    parse = Com_GetParseThreadInfo();
    if (!parse->parseInfoNum)
        Com_Error(ERR_FATAL, "\x15" "Com_EndParseSession: session underflow");
    --parse->parseInfoNum;
}

__declspec(noinline) void __cdecl Com_SetCSV(int csv)
{
    ParseThreadInfo *parse;

    parse = Com_GetParseThreadInfo();
    parse->parseInfo[parse->parseInfoNum].csv = csv != 0;
}

void Com_ScriptErrorDrop(const char *msg, ...)
{
    char string[4096];
    char *ap;
    parseInfo_t *v3;
    ParseThreadInfo *ParseThreadInfo;
    va_list va;

    ParseThreadInfo = Com_GetParseThreadInfo();
    v3 = &ParseThreadInfo->parseInfo[ParseThreadInfo->parseInfoNum];
    va_start(va, msg);
    va_copy(ap, va);
    _vsnprintf(string, 0x1000u, msg, va);
    ap = 0;
    if (ParseThreadInfo->parseInfoNum)
        Com_Error(ERR_DROP, "\x15%sFile %s, line %i: %s", v3->errorPrefix, v3->parseFile, v3->lines, string);
    else
        Com_Error(ERR_DROP, "\x15%s", string);
}

void __cdecl Com_UngetToken()
{
    parseInfo_t *pi;
    ParseThreadInfo *parse;

    parse = Com_GetParseThreadInfo();
    pi = &parse->parseInfo[parse->parseInfoNum];
    if (pi->ungetToken)
        Com_ScriptErrorDrop("UngetToken called twice");
    pi->ungetToken = 1;
    parse->tokenPos = parse->prevTokenPos;
}

const char *__cdecl Com_GetLastTokenPos()
{
    return Com_GetParseThreadInfo()->tokenPos;
}

parseInfo_t *__cdecl Com_Parse(const char **data_p)
{
    parseInfo_t *pi;
    ParseThreadInfo *parse;

    parse = Com_GetParseThreadInfo();
    pi = &parse->parseInfo[parse->parseInfoNum];
    if (pi->ungetToken)
    {
        pi->ungetToken = 0;
        *data_p = pi->backup_text;
        pi->lines = pi->backup_lines;
    }
    return Com_ParseExt(data_p, 1);
}

const char *punctuation[15] =
{
    "+=",
    "-=",
    "*=",
    "/=",
    "&=",
    "|=",
    "++",
    "--",
    "&&",
    "||",
    "<=",
    ">=",
    "==",
    "!=",
    NULL
};

static parseInfo_t *__cdecl Com_ParseExt(const char **data_p, int allowLineBreaks)
{
    int hasNewLines = 0;
    ParseThreadInfo *parse = Com_GetParseThreadInfo();
    parseInfo_t *pi = &parse->parseInfo[parse->parseInfoNum];
    iassert(data_p);
    const char *data = *data_p;
    int len = 0;
    pi->token[0] = 0;

    if (!data)
    {
        *data_p = nullptr;
        return pi;
    }

    pi->backup_lines = pi->lines;
    pi->backup_text = *data_p;
    if (pi->csv)
        return Com_ParseCSV(data_p, allowLineBreaks);

    char c;
    while (true)
    {

        data = SkipWhitespace(data, &hasNewLines);
        if (!data)
        {
            *data_p = nullptr;
            return pi;
        }
        if (hasNewLines && !allowLineBreaks)
            return pi;

        c = *data;
        if (c == '/' && data[1] == '/')
        {

            while (*data && *data != '\n')
                data++;
        }
        else if (c == '/' && data[1] == '*')
        {

            for (c = *data; c; c = *++data)
            {
                if (c == '*' && data[1] == '/')
                    break;
                if (c == '\n')
                    pi->lines++;
            }
            if (*data)
                data += 2;
        }
        else
        {
            break;
        }
    }

    parse->prevTokenPos = parse->tokenPos;
    parse->tokenPos = data;

    if (c == '\"')
    {
        if (pi->keepStringQuotes)
            pi->token[len++] = '\"';
        data++;
        while (true)
        {
            c = *data++;
            if (c == '\\' && (*data == '\"' || *data == '\\'))
            {
                c = *data++;
            }
            else if (c == '\"' || !c)
            {
                if (pi->keepStringQuotes)
                    pi->token[len++] = '\"';
                pi->token[len] = 0;
                *data_p = data;
                return pi;
            }
            else if (*data == '\n')
            {
                pi->lines++;
            }
            if (len < MAX_TOKEN_CHARS - 1)
                pi->token[len++] = c;
        }
    }

    if (pi->spaceDelimited)
    {

        do
        {
            if (len < MAX_TOKEN_CHARS - 1)
                pi->token[len++] = c;
            data++;
            c = *data;
        } while (c > ' ');
    }
    else if ((c >= '0' && c <= '9')
        || (pi->negativeNumbers && c == '-' && data[1] >= '0' && data[1] <= '9')
        || (c == '.' && data[1] >= '0' && data[1] <= '9'))
    {

        do
        {
            if (len < MAX_TOKEN_CHARS - 1)
                pi->token[len++] = c;
            data++;
            c = *data;
        } while ((c >= '0' && c <= '9') || c == '.');

        if (c == 'e' || c == 'E')
        {
            if (len < MAX_TOKEN_CHARS - 1)
                pi->token[len++] = c;
            data++;
            c = *data;
            if (c == '-' || c == '+')
            {
                if (len < MAX_TOKEN_CHARS - 1)
                    pi->token[len++] = c;
                data++;
                c = *data;
            }
            do
            {
                if (len < MAX_TOKEN_CHARS - 1)
                    pi->token[len++] = c;
                data++;
                c = *data;
            } while (c >= '0' && c <= '9');
        }
    }
    else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '/' || c == '\\')
    {

        do
        {
            if (len < MAX_TOKEN_CHARS - 1)
                pi->token[len++] = c;
            data++;
            c = *data;
        } while ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (c >= '0' && c <= '9'));
    }
    else
    {

        for (const char **punc = punctuation; *punc; punc++)
        {
            const int l = (int)strlen(*punc);
            int j;
            for (j = 0; j < l; j++)
            {
                if (data[j] != (*punc)[j])
                    break;
            }
            if (j == l)
            {

                memcpy(pi->token, *punc, l);
                pi->token[l] = 0;
                data += l;
                *data_p = data;
                return pi;
            }
        }

        pi->token[0] = *data;
        pi->token[1] = 0;
        data++;
        *data_p = data;
        return pi;
    }

    if (len == MAX_TOKEN_CHARS)
        len = 0;
    pi->token[len] = 0;
    *data_p = data;
    return pi;
}

static const char *__cdecl SkipWhitespace(const char *data, int *hasNewLines)
{
    ParseThreadInfo *parse = Com_GetParseThreadInfo();
    parseInfo_t *pi = &parse->parseInfo[parse->parseInfoNum];
    int c;
    while ((c = *data) <= ' ')
    {
        if (!c)
            return nullptr;
        if (c == '\n')
        {
            pi->lines++;
            *hasNewLines = 1;
        }
        data++;
    }
    return data;
}

static parseInfo_t *__cdecl Com_ParseCSV(const char **data_p, int allowLineBreaks)
{
    ParseThreadInfo *parse = Com_GetParseThreadInfo();
    parseInfo_t *pi = &parse->parseInfo[parse->parseInfoNum];
    const char *data = *data_p;
    uint32_t len = 0;
    pi->token[0] = 0;
    if (!allowLineBreaks)
    {
        if (*data == '\r')
            return pi;
        if (*data == '\n')
        {

            ++pi->lines;
            return pi;
        }
    }
    else
    {
        while (*data == '\r' || *data == '\n')
            ++data;
    }
    parse->prevTokenPos = parse->tokenPos;
    parse->tokenPos = data;
    while (*data && *data != ',' && *data != '\n')
    {
        if (*data == '\r')
        {
            ++data;
        }
        else if (*data != '"')
        {
            if (len < sizeof(pi->token) - 1)
                pi->token[len++] = *data;
            ++data;
        }
        else
        {

            for (++data;;)
            {
                if (*data == '"')
                {
                    if (data[1] != '"')
                        break;
                    if (len < sizeof(pi->token) - 1)
                        pi->token[len++] = *data;
                    data += 2;
                }
                else
                {
                    if (len < sizeof(pi->token) - 1)
                        pi->token[len++] = *data;
                    data += 1;
                }
            }
            ++data;
        }
    }
    if (*data && *data != '\n')
        ++data;
    *data_p = *data || len ? data : nullptr;
    pi->token[len] = 0;
    return pi;
}

parseInfo_t *__cdecl Com_ParseOnLine(const char **data_p)
{
    parseInfo_t *pi;
    ParseThreadInfo *parse;

    parse = Com_GetParseThreadInfo();
    pi = &parse->parseInfo[parse->parseInfoNum];
    if (pi->ungetToken)
    {
        pi->ungetToken = 0;
        if (!pi->spaceDelimited)
            return pi;
        *data_p = pi->backup_text;
        pi->lines = pi->backup_lines;
    }
    return Com_ParseExt(data_p, 0);
}

__declspec(noinline) void __cdecl Com_SkipRestOfLine(const char **data)
{
    ParseThreadInfo *parse = Com_GetParseThreadInfo();

    parseInfo_t *pi = &parse->parseInfo[parse->parseInfoNum];
    const char *p = *data;
    if (p)
    {
        int c;
        while ((c = *p) != 0)
        {
            ++p;
            if (c == '\n')
            {
                ++pi->lines;
                break;
            }
        }
        *data = p;
    }
}

