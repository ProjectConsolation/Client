#include <universal/q_shared.h>
#include "cmd.h"

#include <script/scr_stringlist.h>
#include <script/scr_vm.h>
#include <universal/assertive.h>
#include <universal/com_files.h>
#include <universal/com_memory.h>
#include <win32/win_local.h>

#include "qcommon.h"
#include "threads.h"

#include <cctype>
#include <cstdlib>
#include <string>

static constexpr int MAX_CMD_LINE = 4096;
static constexpr int MAX_CMD_TOKENS = 512;
static constexpr int MAX_CMD_TEXT_POOL = 8192;

static const char *const PROFILE_CONFIG_FILE = "config_mp.cfg";
static const char *const MACHINE_CONFIG_FILE = "gfxConfig.cfg";

CmdArgs cmd_args;                                   // 0x10752C70
CmdArgs sv_cmd_args;                                // 0x10775540
static CmdArgsPrivate cmd_argsPrivate;              // 0x107755C8
static CmdArgsPrivate sv_cmd_argsPrivate;           // 0x10752D18
static cmd_function_s *cmd_functions;
            // 0x10752CF4
static CmdText cmd_textArray[1];                    // 0x10752D0C
static uint8_t cmd_text_buf[1][MAX_CMD_BUFFER];     // 0x10765540
static int32_t cmd_wait;                            // 0x10752CFC
static bool cmd_insideCBufExecute[1];               // 0x106CDA46

// Cbuf_AddCall
static uint32_t cmd_callCount[1];
static void(__cdecl *cmd_calls[1][32])(int32_t localClientNum);

static void Cmd_ResetArgs(CmdArgs *args, CmdArgsPrivate *argsPriv)
{
    args->nesting = -1;
    argsPriv->totalUsedArgvPool = 0;
    argsPriv->totalUsedTextPool = 0;
}

// jb_mp_s: 0x103F4C40
void __cdecl Cmd_Wait_f()
{
    cmd_wait = Cmd_Argc() == 2 ? atoi(Cmd_Argv(1)) : 1;
}

// jb_mp_s: 0x103F5240
void __cdecl Cmd_Vstr_f()
{
    if (Cmd_Argc() != 2)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "vstr <variablename> : execute a variable command\n");
        return;
    }
    const char *dvarName = Cmd_Argv(1);
    const dvar_s *dvar = Dvar_FindVar(dvarName);
    if (!dvar)
        Com_Printf(CON_CHANNEL_DONT_FILTER, "%s doesn't exist\n", dvarName);
    // SUQOS: DEVIATION - for an enum the DLL uses the index as the address of a text, and crashes.
    else if (dvar->type == DVAR_TYPE_STRING || dvar->type == DVAR_TYPE_ENUM)
        Cbuf_InsertText(0, va("%s\n", Dvar_DisplayableValue(dvar)));
    else
        Com_Printf(CON_CHANNEL_DONT_FILTER, "%s is not a string-based dvar\n", dvar->name);
}

static void __cdecl Cmd_Exec_f();

// jb_mp_s: 0x103F5A70
void __cdecl Cmd_Init()
{
    static cmd_function_s Cmd_List_f_VAR;
    static cmd_function_s Cmd_Exec_f_VAR;
    static cmd_function_s Cmd_Vstr_f_VAR;
    static cmd_function_s Cmd_Wait_f_VAR;

    Cmd_ResetArgs(&cmd_args, &cmd_argsPrivate);
    Cmd_ResetArgs(&sv_cmd_args, &sv_cmd_argsPrivate);
    // SUQOS: DEVIATION - cmdlist is in the Wii build only (Cmd_List_f, 0x174EB8).
    Cmd_AddCommandInternal("cmdlist", Cmd_List_f, &Cmd_List_f_VAR);
    Cmd_AddCommandInternal("exec", Cmd_Exec_f, &Cmd_Exec_f_VAR);
    Cmd_AddCommandInternal("vstr", Cmd_Vstr_f, &Cmd_Vstr_f_VAR);
    Cmd_AddCommandInternal("wait", Cmd_Wait_f, &Cmd_Wait_f_VAR);
}

// jb_mp_s: 0x103F5020
void __cdecl Cmd_AddCommandInternal(const char *cmdName, void(__cdecl *function)(), cmd_function_s *allocedCmd)
{
    iassert(cmdName);
    if (const cmd_function_s *cmd = Cmd_FindCommand(cmdName))
    {
        iassert(cmd == allocedCmd);
        if (function)
            Com_Printf(CON_CHANNEL_SYSTEM, "Cmd_AddCommand: %s already defined\n", cmdName);
        return;
    }
    allocedCmd->name = cmdName;
    allocedCmd->function = function;
    allocedCmd->next = cmd_functions;
    cmd_functions = allocedCmd;
}

static cmd_function_s *Cmd_FindInList(cmd_function_s *list, const char *cmdName)
{
    for (cmd_function_s *cmd = list; cmd; cmd = cmd->next)
    {
        if (!strcmp(cmdName, cmd->name))
            return cmd;
    }
    return nullptr;
}

// jb_mp_s: 0x103F48F0
cmd_function_s *__cdecl Cmd_FindCommand(const char *cmdName)
{
    return Cmd_FindInList(cmd_functions, cmdName);
}

// jb_mp_s: 0x103F4A40
void __cdecl Cbuf_Init()
{
    Sys_EnterCriticalSection(CRITSECT_CBUF);
    cmd_textArray[0].data = cmd_text_buf[0];
    cmd_textArray[0].maxsize = MAX_CMD_BUFFER;
    cmd_textArray[0].cmdsize = 0;
    cmd_insideCBufExecute[0] = false;
    cmd_callCount[0] = 0;
    Sys_LeaveCriticalSection(CRITSECT_CBUF);
}

// jb_mp_s: 0x103F5180
void __cdecl Cbuf_AddText(int32_t localClientNum, const char *text)
{
    Sys_EnterCriticalSection(CRITSECT_CBUF);
    if ((*text == 'p' || *text == 'P') && text[1] >= '0' && text[1] < '0' + STATIC_MAX_LOCAL_CLIENTS)
    {
        localClientNum = text[1] - '0';
        for (text += 2; *text == ' '; ++text)
            ;
    }
    CmdText *cmd_text = &cmd_textArray[localClientNum];
    const int32_t length = (int32_t)strlen(text);
    if (cmd_text->cmdsize + length < cmd_text->maxsize)
    {
        memcpy(&cmd_text->data[cmd_text->cmdsize], text, length + 1);
        cmd_text->cmdsize += length;
    }
    else
    {
        Com_Printf(CON_CHANNEL_SYSTEM, "Cbuf_AddText: overflow\n");
    }
    Sys_LeaveCriticalSection(CRITSECT_CBUF);
}

// jb_mp_s: 0x103F50E0
void __cdecl Cbuf_InsertText(int32_t localClientNum, const char *text)
{
    Sys_EnterCriticalSection(CRITSECT_CBUF);
    CmdText *cmd_text = &cmd_textArray[localClientNum];
    const int32_t length = (int32_t)strlen(text) + 1;
    if (cmd_text->cmdsize + length <= cmd_text->maxsize)
    {
        memmove(&cmd_text->data[length], cmd_text->data, cmd_text->cmdsize);
        memcpy(cmd_text->data, text, length - 1);
        cmd_text->data[length - 1] = '\n';
        cmd_text->cmdsize += length;
    }
    else
    {
        Com_PrintError(CON_CHANNEL_ERROR, "Cbuf_InsertText overflowed\n");
    }
    Sys_LeaveCriticalSection(CRITSECT_CBUF);
}

// Moves the command to the front of the list, so that the ones in use are found first.
static cmd_function_s *Cmd_FindAndPromote(cmd_function_s **list, const char *cmdName)
{
    for (cmd_function_s **prev = list; *prev; prev = &(*prev)->next)
    {
        cmd_function_s *cmd = *prev;
        if (I_stricmp(cmdName, cmd->name))
            continue;
        *prev = cmd->next;
        cmd->next = *list;
        *list = cmd;
        return cmd;
    }
    return nullptr;
}

// Copies the first command of the text to line. Returns how much of the text it takes, with its separator.
// A command ends at the end of the line, or at a ';' outside quotes.
static int32_t Cbuf_GetLine(const uint8_t *text, int32_t textLength, char (&line)[MAX_CMD_LINE])
{
    int32_t quotes = 0;
    int32_t count;
    for (count = 0; count < textLength; ++count)
    {
        if (text[count] == '"')
            ++quotes;
        if ((quotes & 1) == 0 && text[count] == ';' || text[count] == '\n' || text[count] == '\r')
            break;
    }
    if (count >= MAX_CMD_LINE - 1)
        count = MAX_CMD_LINE - 1;
    memcpy(line, text, count);
    line[count] = 0;
    return count == textLength ? count : count + 1;
}

static void Cbuf_ExecuteBufferInternal(
    int32_t localClientNum,
    int32_t controllerIndex,
    const char *buffer,
    void(__cdecl *execFunc)(int, int, char *))
{
    char line[MAX_CMD_LINE];

    iassert(buffer);
    const uint8_t *text = (const uint8_t *)buffer;
    int32_t textLength = (int32_t)strlen(buffer);
    while (textLength)
    {
        const int32_t used = Cbuf_GetLine(text, textLength, line);
        text += used;
        textLength -= used;
        execFunc(localClientNum, controllerIndex, line);
    }
}

// jb_mp_s: 0x103F5580
void __cdecl Cbuf_ExecuteBuffer(int32_t localClientNum, int32_t controllerIndex, const char *buffer)
{
    Cbuf_ExecuteBufferInternal(localClientNum, controllerIndex, buffer, Cmd_ExecuteSingleCommand);
}

static void Cbuf_ExecuteCalls(int32_t localClientNum)
{
    while (cmd_callCount[localClientNum])
    {
        --cmd_callCount[localClientNum];
        void(__cdecl *function)(int32_t) = cmd_calls[localClientNum][0];
        memmove(&cmd_calls[localClientNum][0], &cmd_calls[localClientNum][1],
            sizeof(cmd_calls[0][0]) * cmd_callCount[localClientNum]);
        Sys_LeaveCriticalSection(CRITSECT_CBUF);
        function(localClientNum);
        Sys_EnterCriticalSection(CRITSECT_CBUF);
    }
}

// jb_mp_s: 0x103F5420
static void Cbuf_ExecuteInternal(int32_t localClientNum, int32_t controllerIndex)
{
    char line[MAX_CMD_LINE];

    Sys_EnterCriticalSection(CRITSECT_CBUF);
    Cbuf_ExecuteCalls(localClientNum);
    CmdText *cmdText = &cmd_textArray[localClientNum];
    while (cmdText->cmdsize)
    {
        if (cmd_wait)
        {
            --cmd_wait;
            break;
        }
        const int32_t used = Cbuf_GetLine(cmdText->data, cmdText->cmdsize, line);
        cmdText->cmdsize -= used;
        memmove(cmdText->data, &cmdText->data[used], cmdText->cmdsize);
        Sys_LeaveCriticalSection(CRITSECT_CBUF);
        Cmd_ExecuteSingleCommand(localClientNum, controllerIndex, line);
        Sys_EnterCriticalSection(CRITSECT_CBUF);
    }
    Sys_LeaveCriticalSection(CRITSECT_CBUF);
}

// An error that goes back to the menu can come out of the middle of a command.
void Cmd_ResetAfterError()
{
    Cmd_ResetArgs(&cmd_args, &cmd_argsPrivate);
    cmd_insideCBufExecute[0] = false;
}

// jb_mp_s: 0x103F58D0
// The DLL then runs a second buffer with commands for the server (Cbuf_SV_Execute, 0x103F5740), but nothing in it ever
// writes to that buffer.
void __cdecl Cbuf_Execute(int32_t localClientNum, int32_t controllerIndex)
{
    vassert(!cmd_insideCBufExecute[localClientNum], "%s", "Nesting Cbuf_Execute() is not allowed.");
    cmd_insideCBufExecute[localClientNum] = true;
    Cbuf_ExecuteInternal(localClientNum, controllerIndex);
    cmd_insideCBufExecute[localClientNum] = false;
}

// jb_mp_s: 0x103F4960
static bool Cmd_IsWhiteSpaceChar(uint8_t letter)
{
    iassert(letter != '\0');
    return letter != 20 && letter != 21 && letter != 22 && letter <= ' ';
}

// jb_mp_s: 0x103F4B50
static void Cmd_AddTextPoolChar(CmdArgsPrivate *argsPriv, char c)
{
    argsPriv->textPool[argsPriv->totalUsedTextPool] = c;
    if (argsPriv->totalUsedTextPool < MAX_CMD_TEXT_POOL - 2)
        ++argsPriv->totalUsedTextPool;
}

static void Cmd_AddTextPoolString(CmdArgsPrivate *argsPriv, const uint8_t *text)
{
    for (; *text; ++text)
        Cmd_AddTextPoolChar(argsPriv, (char)*text);
    Cmd_AddTextPoolChar(argsPriv, 0);
}

static bool Cmd_IsCommentStart(const uint8_t *text)
{
    return text[0] == '/' && (text[1] == '/' || text[1] == '*');
}

// Skips spaces and /* */ comments. Returns null at the end of the text, which a // comment is too.
static const uint8_t *Cmd_SkipToToken(const uint8_t *text)
{
    while (*text)
    {
        if (Cmd_IsWhiteSpaceChar(*text))
        {
            ++text;
            continue;
        }
        if (!Cmd_IsCommentStart(text))
            return text;
        if (text[1] == '/')
            return nullptr;
        for (text += 2; *text && (*text != '*' || text[1] != '/'); ++text)
            ;
        if (*text)
            text += 2;
    }
    return nullptr;
}

// jb_mp_s: 0x103F4C80
// The last token that max_tokens allows takes the whole rest of the text, quotes and all.
static int32_t Cmd_TokenizeStringInternal(const char *text_in, int32_t max_tokens, const char **argv, CmdArgsPrivate *argsPriv)
{
    iassert(text_in);
    int32_t argc = 0;
    const uint8_t *text = (const uint8_t *)text_in;
    while ((text = Cmd_SkipToToken(text)) != nullptr)
    {
        argv[argc++] = &argsPriv->textPool[argsPriv->totalUsedTextPool];
        if (argc == max_tokens)
        {
            Cmd_AddTextPoolString(argsPriv, text);
            break;
        }
        if (*text == '"')
        {
            for (++text; *text && *text != '"'; ++text)
            {
                if (*text == '\\' && text[1] == '"')
                    ++text;
                Cmd_AddTextPoolChar(argsPriv, (char)*text);
            }
            if (*text)
                ++text;
        }
        else
        {
            do
                Cmd_AddTextPoolChar(argsPriv, (char)*text++);
            while (*text && !Cmd_IsWhiteSpaceChar(*text) && !Cmd_IsCommentStart(text));
        }
        Cmd_AddTextPoolChar(argsPriv, 0);
    }
    return argc;
}

// jb_mp_s: 0x103F4E60
static void Cmd_TokenizeStringKernel(const char *text_in, int32_t max_tokens, CmdArgs *args, CmdArgsPrivate *argsPriv)
{
    vassert(max_tokens <= MAX_CMD_TOKENS - argsPriv->totalUsedArgvPool, "%i, %i", max_tokens,
        MAX_CMD_TOKENS - argsPriv->totalUsedArgvPool);
    // SUQOS: DEVIATION - the DLL does not check the depth and writes past the arrays.
    if (++args->nesting >= CMD_MAX_NESTING)
        Com_Error(ERR_FATAL, "Too many nested commands: %i", args->nesting);
    const int32_t nesting = args->nesting;
    const int32_t textPoolStart = argsPriv->totalUsedTextPool;
    args->localClientNum[nesting] = -1;
    args->controllerIndex[nesting] = 0;
    args->argv[nesting] = &argsPriv->argvPool[argsPriv->totalUsedArgvPool];
    args->argc[nesting] = Cmd_TokenizeStringInternal(text_in, max_tokens, args->argv[nesting], argsPriv);
    argsPriv->totalUsedArgvPool += args->argc[nesting];
    argsPriv->usedTextPool[nesting] = argsPriv->totalUsedTextPool - textPoolStart;
}

// jb_mp_s: 0x103F4B20
static void Cmd_EndTokenizedStringKernel(CmdArgs *args, CmdArgsPrivate *argsPriv)
{
    if (args->nesting < 0 || args->nesting >= CMD_MAX_NESTING)
        Com_Error(ERR_FATAL, "More commands ended than started: %i", args->nesting);
    argsPriv->totalUsedArgvPool -= args->argc[args->nesting];
    argsPriv->totalUsedTextPool -= argsPriv->usedTextPool[args->nesting];
    --args->nesting;
}

void __cdecl Cmd_TokenizeString(char *text_in)
{
    Cmd_TokenizeStringKernel(text_in, MAX_CMD_TOKENS - cmd_argsPrivate.totalUsedArgvPool, &cmd_args, &cmd_argsPrivate);
}

void __cdecl Cmd_EndTokenizedString()
{
    Cmd_EndTokenizedStringKernel(&cmd_args, &cmd_argsPrivate);
}

void Cmd_ForEach(void (*visitor)(const char *name, void *data), void *data)
{
    for (const cmd_function_s *cmd = cmd_functions; cmd; cmd = cmd->next)
        visitor(cmd->name, data);
}

// jb_mp_s: 0x103F4890
void __cdecl Cmd_RemoveCommand(const char *cmdName)
{
    for (cmd_function_s **back = &cmd_functions; *back; back = &(*back)->next)
    {
        if (!strcmp(cmdName, (*back)->name))
        {
            *back = (*back)->next;
            return;
        }
    }
}

static void Cmd_ExecuteTokenized(int32_t localClientNum, char *text)
{
    const cmd_function_s *cmd = Cmd_FindAndPromote(&cmd_functions, Cmd_Argv(0));
    if (cmd && cmd->function)
    {
        cmd->function();
        return;
    }
    if (Dvar_Command())
        return;
    if (cmd_gameCommand && cmd_gameCommand(text))
        return;
    if (cmd_forwardToServer)
        cmd_forwardToServer(text);
    else
        Com_Printf(CON_CHANNEL_DONT_FILTER, "Unknown command \"%s\"\n", Cmd_Argv(0));
}

// jb_mp_s: 0x103F52D0
void __cdecl Cmd_ExecuteSingleCommand(int32_t localClientNum, int32_t controllerIndex, char *text)
{
    iassert(Sys_IsMainThread());
    vassert(localClientNum == 0, "%i not in [0, 1)", localClientNum);
    Cmd_TokenizeString(text);
    if (Cmd_Argc())
    {
        cmd_args.localClientNum[cmd_args.nesting] = localClientNum;
        cmd_args.controllerIndex[cmd_args.nesting] = controllerIndex;
        Cmd_ExecuteTokenized(localClientNum, text);
    }
    Cmd_EndTokenizedString();
}

void __cdecl Cmd_List_f()
{
    const char *match = Cmd_Argc() > 1 ? Cmd_Argv(1) : nullptr;
    int32_t count = 0;
    for (const cmd_function_s *cmd = cmd_functions; cmd; cmd = cmd->next)
    {
        if (match && !Com_Filter(match, (char *)cmd->name, 0))
            continue;
        Com_Printf(CON_CHANNEL_DONT_FILTER, "%s\n", cmd->name);
        ++count;
    }
    Com_Printf(CON_CHANNEL_DONT_FILTER, "%i commands\n", count);
}

// 0x1055FCC8. The words that a command from a config on the disk may not have in it.
// The test below makes the command lower case first, so the four with a capital letter never match. That is how the DLL
// has it.
static const char *const s_diskCmdBlacklist[] = {
    "con_minicon", "callvote", "clientkick", "tempBanClient", "g_password", "vid_restart", "map_restart", "map_rotate",
    "timescale", "writedefaults", "writeconfig", "compassmaxrange", "exec", "updatedvarsfromprofile", "tempBanUser",
    "g_gravity", "g_knockback", "g_speed", "com_maxfps", "cg_viewpersbond", "mike_view", "cg_buyable_items_balance",
    "cg_buyable_items_total_money", "cg_rival", "xsignout", "shellExecute", "cmdlist", "loadzone", "tellaclienttorejoin",
    "uiscript", "cg_updateAvailableMoney", "cg_updateCustomLoadoutDvars",
};

// jb_mp_s: 0x103F4BD0
// Changes the command: everything that comes from a config on the disk is run in lower case.
static bool Cmd_IsAllowedFromDisk(const char *text)
{
    std::string lower(text);
    for (char &letter : lower)
        letter = (char)tolower((uint8_t)letter);
    for (const char *word : s_diskCmdBlacklist)
    {
        if (lower.find(word) != std::string::npos)
            return false;
    }
    return true;
}

static void __cdecl Cmd_ExecuteSingleCommandFromDisk(int localClientNum, int controllerIndex, char *text)
{
    if (Cmd_IsAllowedFromDisk(text))
        Cmd_ExecuteSingleCommand(localClientNum, controllerIndex, text);
}

// jb_mp_s: 0x103ECCA0 (reading), 0x103ECD50 (writing)
// The config files are xored with this key (0x104C2C88). The same call turns them into text and back.
void __cdecl Cmd_CryptConfig(char *text, int length)
{
    static const uint8_t configKey[16] = {
        0x0F, 0x2C, 0x48, 0x9B, 0xB3, 0x16, 0xE5, 0x03, 0x53, 0xFF, 0xB4, 0x60, 0x25, 0xA3, 0xF1, 0x87,
    };

    for (int i = 0; i < length; ++i)
        text[i] ^= configKey[i % sizeof(configKey)];
}

// Half of the bytes of the key have the top bit, so in an xored config the fourth byte always has it.
static bool Cmd_IsConfigCrypted(const char *text, int length)
{
    return length >= 4 && (text[3] & 0x80) != 0;
}

// jb_mp_s: 0x103F5820
bool __cdecl Cmd_ExecFromDisk(int32_t localClientNum, int32_t controllerIndex, const char *filename)
{
    char *text;

    const int32_t length = FS_ReadFile(filename, (void **)&text);
    if (!text)
        return false;
    // SUQOS: DEVIATION - a config that is plain text (edited by hand) can be read too.
    if ((strstr(filename, MACHINE_CONFIG_FILE) || strstr(filename, PROFILE_CONFIG_FILE)) && Cmd_IsConfigCrypted(text, length))
        Cmd_CryptConfig(text, length);
    Com_Printf(CON_CHANNEL_SYSTEM, "execing %s from disk\n", filename);
    // jb_mp_s: 0x103F5650
    Cbuf_ExecuteBufferInternal(localClientNum, controllerIndex, text, Cmd_ExecuteSingleCommandFromDisk);
    FS_FreeFile(text);
    return true;
}

const char *(*cmd_readRawFile)(const char *name);
bool (*cmd_readLooseFile)(const std::string &name, std::string *text);
bool (*cmd_gameCommand)(const char *text);
void (*cmd_forwardToServer)(const char *text);

// jb_mp_s: 0x103F5910
static bool Cmd_ExecFromFastFile(int32_t localClientNum, int32_t controllerIndex, const char *filename)
{
    const char *buffer = cmd_readRawFile(filename);
    if (!buffer)
        return false;
    const std::string text = buffer;
    Com_Printf(CON_CHANNEL_SYSTEM, "execing %s from fastfile\n", filename);
    Cbuf_ExecuteBuffer(localClientNum, controllerIndex, text.c_str());
    return true;
}

// jb_mp_s: 0x103F5960
// The DLL leaves out the fastfile part, without a word, until configuration_mp or the renderer is there.
static void __cdecl Cmd_Exec_f()
{
    char filename[64];

    if (Cmd_Argc() != 2)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "exec <filename> : execute a script file\n");
        return;
    }
    I_strncpyz(filename, Cmd_Argv(1), sizeof(filename));
    Com_DefaultExtension(filename, sizeof(filename), ".cfg");
    const char *name = Com_GetFilenameSubString(filename);
    if (!I_stricmp(name, PROFILE_CONFIG_FILE) || !I_stricmp(name, MACHINE_CONFIG_FILE))
    {
        Cmd_ExecFromDisk(0, 0, filename);
        return;
    }
    // SUQOS: DEVIATION - loose files come first, as in the Client mod.
    if (std::string text; cmd_readLooseFile && cmd_readLooseFile(filename, &text))
    {
        Com_Printf(CON_CHANNEL_SYSTEM, "execing %s from a loose file\n", filename);
        Cbuf_AddText(0, (text + "\n").c_str());
        return;
    }
    if (Cmd_ExecFromFastFile(0, 0, filename))
        return;
    // SUQOS: DEVIATION - a .cfg on the disk can be run too, with the same limits as the player's own config.
    if (!Cmd_ExecFromDisk(0, 0, filename))
        Com_PrintError(CON_CHANNEL_SYSTEM, "couldn't exec %s\n", Cmd_Argv(1));
}

// Not in QoS. Kept for callers outside this file; each goes when its last caller does.

// The script function notifyOnCommand: g_client_script_cmd.cpp, g_cmds_mp.cpp, g_main_mp.cpp, bot_killstreaks.cpp
struct cmd_notify_t
{
    int32_t clientNum;
    uint16_t bindIndex;
    uint16_t notify;
};
static_assert(sizeof(cmd_notify_t) == 0x8);

