#pragma once
#include <cstdint>
#include <string>
#include <universal/assertive.h>

#define STATIC_MAX_LOCAL_CLIENTS 1

#define CMD_MAX_NESTING 8
#define MAX_CMD_BUFFER 0x10000

struct CmdArgs
{
    int nesting;
    int localClientNum[CMD_MAX_NESTING];
    int controllerIndex[CMD_MAX_NESTING];
    int argc[CMD_MAX_NESTING];
    const char **argv[CMD_MAX_NESTING];
};
struct CmdArgsPrivate
{
    char textPool[8192];
    const char *argvPool[512];
    int usedTextPool[CMD_MAX_NESTING];
    int totalUsedArgvPool;
    int totalUsedTextPool;
};

struct cmd_function_s
{
    cmd_function_s *next;
    const char *name;
    void(__cdecl *function)();

    const char *autoCompleteDir;
    const char *autoCompleteExt;
};

struct CmdText
{
    uint8_t *data;
    int maxsize;
    int cmdsize;
};

extern CmdArgs cmd_args;
extern CmdArgs sv_cmd_args;

inline int Cmd_Argc()
{
    iassert(cmd_args.nesting >= 0 && cmd_args.nesting < CMD_MAX_NESTING);
    return cmd_args.argc[cmd_args.nesting];
}

inline const char *Cmd_Argv(int argIndex)
{
    iassert(cmd_args.nesting >= 0 && cmd_args.nesting < CMD_MAX_NESTING);
    iassert(argIndex >= 0);
    if (argIndex < cmd_args.argc[cmd_args.nesting])
        return cmd_args.argv[cmd_args.nesting][argIndex];
    return "";
}

void __cdecl Cmd_Wait_f();
void __cdecl Cbuf_Init();
void __cdecl Cbuf_AddText(int localClientNum, const char *text);
void __cdecl Cbuf_InsertText(int localClientNum, const char *text);

// Where exec finds the raw files of the zones. Null when there is no such file.
extern const char *(*cmd_readRawFile)(const char *name);
extern bool (*cmd_readLooseFile)(const std::string &name, std::string *text); // of the Client mod; may be null
extern bool (*cmd_gameCommand)(const char *text); // before that the game, while it runs: SV_GameCommand
extern void (*cmd_forwardToServer)(const char *text); // a command that nobody knows: CL_ForwardCommandToServer
void __cdecl Cmd_CryptConfig(char *text, int length);
void __cdecl Cbuf_ExecuteBuffer(int localClientNum, int controllerIndex, const char *buffer);
void __cdecl Cbuf_Execute(int localClientNum, int controllerIndex);
void __cdecl Cmd_Vstr_f();

void __cdecl Cmd_TokenizeString(char *text_in);
void __cdecl Cmd_EndTokenizedString();

cmd_function_s *__cdecl Cmd_FindCommand(const char *cmdName);
void __cdecl Cmd_AddCommandInternal(const char *cmdName, void(__cdecl *function)(), cmd_function_s *allocedCmd);
void __cdecl Cmd_RemoveCommand(const char *cmdName);

void __cdecl Cmd_ExecuteSingleCommand(int localClientNum, int controllerIndex, char *text);
void __cdecl Cmd_List_f();
bool __cdecl Cmd_ExecFromDisk(int localClientNum, int controllerIndex, const char *filename);
void __cdecl Cmd_CryptConfig(char *text, int length);
void __cdecl Cmd_Init();

