#pragma once
#include <cstdint>

struct parseInfo_t
{
    char token[1024];
    int lines;
    bool ungetToken;
    bool spaceDelimited;
    bool keepStringQuotes;
    bool csv;
    bool negativeNumbers;

    const char *errorPrefix;
    const char *warningPrefix;
    int backup_lines;
    const char *backup_text;
    const char *parseFile;
};

struct ParseThreadInfo
{
    parseInfo_t parseInfo[16];
    int parseInfoNum;
    const char *tokenPos;
    const char *prevTokenPos;
    char line[1024];
};

void __cdecl Com_InitParse();
void __cdecl Com_BeginParseSession(const char *filename);
void __cdecl Com_EndParseSession();

__declspec(noinline) void __cdecl Com_SetCSV(int csv);

void Com_ScriptErrorDrop(const char *msg, ...);

void __cdecl Com_UngetToken();

const char *__cdecl Com_GetLastTokenPos();
parseInfo_t *__cdecl Com_Parse(const char **data_p);
inline parseInfo_t *Com_Parse(char **data_p)
{
    return Com_Parse((const char **)data_p);
}
parseInfo_t *__cdecl Com_ParseOnLine(const char **data_p);
inline parseInfo_t *__cdecl Com_ParseOnLine(char **data_p)
{
    return Com_ParseOnLine((const char **)data_p);
}
__declspec(noinline) void __cdecl Com_SkipRestOfLine(const char **data);

