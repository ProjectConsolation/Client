#include <client/con_channels.h>
#include <universal/q_shared.h>
#include "qcommon.h"

#include "cmd.h"
#include "threads.h"
#include "../win32/win_local.h"

#include <universal/com_memory.h>
#include "com_playerprofile.h"
#include <universal/com_files.h>
#include <stringed/stringed_hooks.h>
#include "files.h"
#include <script/scr_main.h>
#include <script/scr_parsetree.h>
#include <script/scr_vm.h>
#include <win32/win_localize.h>
#include <qcommon/buildnumber.h>
#include <script/scr_animtree.h>

static void Com_OpenLogFile();
static void __cdecl Com_LogPrintMessage(int channel, const char* msg);

static char __cdecl Com_ErrorIsNotice(const char* errorMessage);


#include <setjmp.h>


uint32_t com_errorPrintsCount;

int com_errorEntered;

int com_consoleLogOpenFailed;

const dvar_t *com_dedicated;

const dvar_t *com_hiDef;
const dvar_t *com_animCheck;
const dvar_t *com_developer_script;
static const dvar_t *com_scripterrordialog;
const dvar_t *dev_timescale;
const dvar_t *com_maxfps;
const dvar_t *sv_useMapPreloading;
const dvar_t *ui_errorMessage;

const dvar_t *com_wideScreen;
const dvar_t *ui_errorTitle;

const dvar_t *sv_paused;
const dvar_t *com_fixedtime;

const dvar_t *com_logfile;
const dvar_t *cl_paused;

const dvar_t *version;
const dvar_t *com_sv_running;

const dvar_t *com_statmon;
const dvar_t *com_filter_output;
const dvar_t *com_developer;


#define MAX_NUM_ARGVS	50

static char* rd_buffer = NULL;
static void(QDECL* rd_flush)(char*) = NULL;
static uint32_t rd_buffersize = 0;

char com_errorMessage[4096];

fileHandle_t logfile;

int com_numConsoleLines;
char *com_consoleLines[32];

#define WEAPMEMSOURCE_NONE 0

errorParm_t errorcode;

int com_safemode;

int opening_qconsole;

const char *noPopupError = "COOP_END_GAME_NO_NOTICE";

const char *noticeErrors[16] =
{
  "EXE_SERVER_DISCONNECTED",
  "EXE_DISCONNECTED",
  "EXE_SERVERISFULL",
  "XBOXLIVE_SIGNEDOUTOFLIVE",
  "XBOXLIVE_CANTJOINSESSION",
  "XBOXLIVE_MPNOTALLOWED",
  "XBOXLIVE_MUSTLOGIN",
  "XBOXLIVE_LOGGEDOFF",
  "XBOXLIVE_SIGNEDOUT",
  "XBOXLIVE_VOICECHATRESTRICTED",
  "MENU_RESETCUSTOMCLASSES",
  "XBOXLIVE_NETCONNECTION",
  "MENU_CORRUPT_STATS_WARNING_OFFLINE",
  "MENU_CORRUPT_STATS_WARNING_ONLINE",
  "MENU_STATS_WRONG_VERSION_WARNING",
  ""
};

// SUQOS: DEVIATION - for the consoles. Every thread may print.
void (*com_printSink)(int channel, const char *msg, int error);

void QDECL Com_PrintMessage(int channel, const char* msg, int error)
{
    if (com_printSink && channel != CON_CHANNEL_LOGFILEONLY)
        com_printSink(channel, msg, error);

    fprintf(stderr, "%s", msg);

	if (rd_buffer)
	{
		if (channel != CON_CHANNEL_LOGFILEONLY)
		{
			Sys_EnterCriticalSection(CRITSECT_RD_BUFFER);
			if (strlen(rd_buffer) + strlen(msg) > rd_buffersize - 1)
			{
				rd_flush(rd_buffer);
				*rd_buffer = 0;
			}
			I_strncat(rd_buffer, rd_buffersize, msg);
			Sys_LeaveCriticalSection(CRITSECT_RD_BUFFER);
		}
	}
	else
	{
		if (*msg == 94 && msg[1])
			msg += 2;
		if (channel != CON_CHANNEL_LOGFILEONLY
			&& (!com_filter_output || !com_filter_output->current.enabled
				|| Con_IsChannelVisible(CON_DEST_CONSOLE, channel, 3)))
		{
			Sys_Print(msg);
		}
		if (channel != CON_CHANNEL_CONSOLEONLY && com_logfile)
			Com_LogPrintMessage(channel, msg); // SUQOS: DEVIATION - the log is always written. logfile 2: at once
	}

}

void (QDECL Com_Printf)(int channel, const char* fmt, ...)
{
	char string[4096];
	va_list va;

	va_start(va, fmt);
	_vsnprintf(string, 0x1000u, fmt, va);
	string[4095] = 0;
	Com_PrintMessage(channel, string, 0);
}

typedef enum
{
	PRE_READ,
	PRE_WRITE,
	PRE_READ_WRITE
} e_prefetch;

#define EMMS_INSTRUCTION	__asm emms

static void __cdecl Com_LogPrintMessage(int channel, const char* msg)
{
    Sys_EnterCriticalSection(CRITSECT_CONSOLE);
    if (FS_Initialized())
    {
        if (!logfile)
            Com_OpenLogFile();
        if (logfile)
        {
            FS_WriteLog(msg, strlen(msg), logfile);
            if (com_logfile->current.integer > 1)
                FS_Flush(logfile);
        }
    }
    Sys_LeaveCriticalSection(CRITSECT_CONSOLE);
}

static void Com_OpenLogFile()
{
    const char* BuildNumber;
    const char* v1;
    __int64 aclock;
    tm* newtime;

    if (Sys_IsMainThread() && !opening_qconsole)
    {
        opening_qconsole = 1;
        _time64(&aclock);
        newtime = _localtime64(&aclock);
        logfile = FS_FOpenTextFileWrite("console_mp.log");
        com_consoleLogOpenFailed = logfile == 0;
        v1 = asctime(newtime);
        BuildNumber = getBuildNumber();
        Com_Printf(CON_CHANNEL_SYSTEM, "Build %s\nlogfile opened on %s\n", BuildNumber, v1);
        opening_qconsole = 0;
    }
}

void Com_PrintError(int channel, const char *fmt, ...)
{
    char msg[4096] = { 0 };
    va_list va;
    va_start(va, fmt);
    vsnprintf(msg, sizeof(msg), fmt, va);
    va_end(va);
    ++com_errorPrintsCount;
    Com_PrintMessage(channel, msg, 3);
}

void Com_PrintWarning(int channel, const char *fmt, ...)
{
    char dest[4096];
    int v3;
    va_list va;

    va_start(va, fmt);
    I_strncpyz(dest, "^3", 4096);
    v3 = &dest[strlen(dest) + 1] - &dest[1];
    _vsnprintf(&dest[v3], 4096 - v3, fmt, va);
    dest[4095] = 0;
    Com_PrintMessage(channel, dest, 2);
}

void __cdecl Com_SetLocalizedErrorMessage(const char* localizedErrorMessage, const char* titleToken)
{
    ui_errorMessage = Dvar_RegisterString("ui_errorMessage", (char*)"", DVAR_ROM, "Most recent error message");
    ui_errorTitle = Dvar_RegisterString(
        "com_errorTitle",
        (char*)"",
        DVAR_ROM,
        "Title of the most recent error message");
    const char *translation = SEH_LocalizeTextMessage(titleToken, "error message", LOCMSG_NOERR);
    if (translation)
        Dvar_SetString((dvar_s*)ui_errorTitle, (char*)translation);
    else
        Dvar_SetString((dvar_s*)ui_errorTitle, (char*)"");
    Dvar_SetString((dvar_s*)ui_errorMessage, (char*)localizedErrorMessage);
    I_strncpyz(com_errorMessage, localizedErrorMessage, 4096);
}

void __cdecl Com_SetErrorMessage(char* errorMessage)
{
    iassert(errorMessage);
    iassert(errorMessage[0]);
    Sys_EnterCriticalSection(CRITSECT_ERROR_MESSAGE);

    if (!I_stricmp(errorMessage, noPopupError))
    {
        Sys_LeaveCriticalSection(CRITSECT_ERROR_MESSAGE);
        return;
    }
    const char *title;
    if (errorcode == ERR_SERVERDISCONNECT || Com_ErrorIsNotice(errorMessage))
        title = "MENU_NOTICE";
    else
        title = "MENU_ERROR";
    const char *translation = SEH_LocalizeTextMessage(errorMessage, "error message", LOCMSG_NOERR);
    if (!translation)
        translation = errorMessage;
    Com_SetLocalizedErrorMessage(translation, title);
    Sys_LeaveCriticalSection(CRITSECT_ERROR_MESSAGE);
}

static char __cdecl Com_ErrorIsNotice(const char* errorMessage)
{
    int i;

    for (i = 0; *noticeErrors[i]; ++i)
    {
        if (!I_stricmp(noticeErrors[i], errorMessage))
            return 1;
    }
    return 0;
}

static __forceinline void Com_EnterError_Inline()
{
    Sys_EnterCriticalSection(CRITSECT_COM_ERROR);
}

static __forceinline void Com_LeaveError_Inline()
{
    Sys_LeaveCriticalSection(CRITSECT_COM_ERROR);
}

static __declspec(noinline) void Com_LeaveError()
{
    Com_LeaveError_Inline();
}

// The QoS engine leaves a failed step with an exception and not with longjmp. Must not return.
void (*com_errorHandler)(bool isFatal, const char *text);

void Com_Error(errorParm_t code, const char* fmt, ...)
{
    Com_EnterError_Inline();
    if (com_errorEntered > 0)
    {
        Com_SetErrorMessage(com_errorMessage);
        Sys_Error(ui_errorMessage->current.string);
    }
    if (com_errorEntered > 1)
        Sys_Error("\x15" "too many recursive errors at error: %s", com_errorMessage);
    ++com_errorEntered;
    va_list va;
    va_start(va, fmt);
    _vsnprintf(com_errorMessage, sizeof(com_errorMessage), fmt, va);
    com_errorMessage[sizeof(com_errorMessage) - 1] = 0;
    va_end(va);

    Com_PrintError(CON_CHANNEL_ERROR, "Com_Error(%d): %s\n", (int)code,
                   com_errorMessage[0] == '\x15' ? com_errorMessage + 1 : com_errorMessage);
    if (com_errorHandler)
    {
        --com_errorEntered;
        Com_LeaveError();
        // An error of a script is only told, and the script goes on or ends by itself.
        if (code != ERR_SCRIPT && code != ERR_LOCALIZATION)
            com_errorHandler(code == ERR_FATAL, com_errorMessage);
        return;
    }
    if (Sys_IsDatabaseThread())
        Sys_Error("%s", com_errorMessage);
    errorcode = code;
    Com_LeaveError();
    longjmp(*(jmp_buf *)Sys_GetValue(2), -1);
}

static char s_commandLine[1024];

static __forceinline void Com_ParseCommandLine(char* commandLine)
{
    iassert( commandLine );
    I_strncpyz(s_commandLine, commandLine, sizeof(s_commandLine));
    com_consoleLines[0] = commandLine;
    com_numConsoleLines = 1;
    while (*commandLine)
    {
        if (*commandLine == 43 || *commandLine == 10)
        {
            if (com_numConsoleLines == 32)
                return;
            com_consoleLines[com_numConsoleLines++] = commandLine + 1;
            *commandLine = 0;
        }
        ++commandLine;
    }
}

int __cdecl Com_SafeMode()
{
    bool v3;
    int i;

    for (i = 0; i < com_numConsoleLines; ++i)
    {
        Cmd_TokenizeString(com_consoleLines[i]);
        v3 = 1;
        if (I_stricmp(Cmd_Argv(0), "safe"))
        {
            if (I_stricmp(Cmd_Argv(0), "dvar_restart"))
                v3 = 0;
        }
        Cmd_EndTokenizedString();
        if (v3)
        {
            *com_consoleLines[i] = 0;
            return 1;
        }
    }
    return com_safemode;
}

void __cdecl Com_StartupVariable(const char* match)
{
    int lineIndex;

    for (lineIndex = 0; lineIndex < com_numConsoleLines; ++lineIndex)
    {
        Cmd_TokenizeString(com_consoleLines[lineIndex]);
        if (!match || !strcmp(Cmd_Argv(1), match))
        {
            if (I_stricmp(Cmd_Argv(0), "set"))
            {
                if (!I_stricmp(Cmd_Argv(0), "seta"))
                    Dvar_SetA_f();
            }
            else
            {
                Dvar_Set_f();
            }
        }
        Cmd_EndTokenizedString();
    }
}

void __cdecl Com_SetScriptSettings()
{
    Scr_Settings(
        (com_developer->current.integer || com_logfile->current.integer),
        com_developer_script->current.enabled,
        com_developer->current.integer,
        com_scripterrordialog->current.enabled
    );
}

// The part of the start that the QoS program (src/qcommon/com_main.cpp) shares with the base: no zones, window or client.
static void Com_InitCore_Try_Block_Function(char *commandLine)
{
    Com_ParseCommandLine(commandLine);
    SL_Init();
    Swap_Init();
    Cbuf_Init();
    Cmd_Init();
    Com_StartupVariable(0);
    Com_InitDvars();
    Com_InitHunkMemory();
    Scr_InitProgramHunkUser();
    Scr_InitAllocNodeUser();
    LargeLocalInit();
    Sys_InitCmdEvents();
    FS_InitFilesystem();
}

// The + parts of the command line, one command each, for the QoS engine.
int Com_GetConsoleLineCount()
{
    return com_numConsoleLines;
}

const char *Com_GetConsoleLine(int index)
{
    return com_consoleLines[index];
}

void Com_InitCore(char *commandLine)
{
    if (!setjmp(*(jmp_buf *)Sys_GetValue(2)))
        Com_InitCore_Try_Block_Function(commandLine);
    else
        Sys_Error(va("Error during initialization:\n%s\n", com_errorMessage));
}

// jb_mp_s: 0x103F6920
void Com_InitDvars()
{
    com_dedicated = Dvar_RegisterInt("dedicated", 0, 0, 2, DVAR_LATCH, "True if this is a dedicated server");
    if (com_dedicated->current.integer)
        Dvar_RegisterInt("dedicated", 0, 0, 2, DVAR_ROM, "True if this is a dedicated server");
    com_maxfps = Dvar_RegisterInt("com_maxfps", 30, 0, 1000, DVAR_ROM, "Cap frames per second");
    Dvar_RegisterString("xenonGame", "true", DVAR_ROM, "True if running on XBox 360");
    Dvar_RegisterString("BxGame", "true", DVAR_ROM, "True if running on PC (Beenox version)");
    Dvar_RegisterString("consoleGame", "true", DVAR_ROM, "True if running on a console");
    dvar_modifiedFlags |= DVAR_ARCHIVE;
    com_developer = Dvar_RegisterInt("developer", 0, 0, 2, DVAR_ROM, "Enable development options");
    com_developer_script = Dvar_RegisterBool("developer_script", false, DVAR_NOFLAG, "Enable developer script comments");
    com_scripterrordialog = Dvar_RegisterBool(
        "com_scripterrordialog", false, DVAR_ROM, "Enable on screen display of script runtime error dialogs");
    com_logfile = Dvar_RegisterInt(
        "logfile", 0, 0, 2, DVAR_ROM, "Write to log file - 0 = disabled, 1 = async file write, 2 = Sync every write");
    com_statmon = Dvar_RegisterBool("com_statmon", false, DVAR_NOFLAG, "Draw stats monitor");
    dev_timescale = Dvar_RegisterFloat("timescale", 1.0f, 0.001f, 1000.0f, 0x1008, "Scale time of each frame");
    com_fixedtime = Dvar_RegisterInt("fixedtime", 0, 0, 1000, DVAR_CHEAT, "Use a fixed time rate for each frame");
    sv_paused = Dvar_RegisterInt("sv_paused", 0, 0, 2, DVAR_ROM, "Pause the server");
    cl_paused = Dvar_RegisterInt("cl_paused", 0, 0, 2, DVAR_ROM, "Pause the client");
    Dvar_RegisterBool(
        "useMapPreloading", true, DVAR_NOFLAG, "Whether to start loading the map before connecting to server");
    sv_useMapPreloading = Dvar_RegisterBool(
        "useSvMapPreloading", true, DVAR_NOFLAG, "Whether to start loading the map before starting the server");
    Dvar_RegisterBool("cl_ignoreinput", false, DVAR_ROM, "Ignore button and stick presses (except in UI)");
    com_sv_running = Dvar_RegisterBool("sv_running", false, DVAR_ROM, "Server is running");
    com_filter_output = Dvar_RegisterBool(
        "com_filter_output", false, DVAR_NOFLAG, "Use console filters for filtering output.");
    Dvar_RegisterBool("com_profilefirstrun", false, DVAR_NOFLAG, "Check if it is the first run of a profile");
    com_animCheck = Dvar_RegisterBool("com_animCheck", false, DVAR_NOFLAG, "Check anim tree");
    com_hiDef = Dvar_RegisterBool("hiDef", true, DVAR_ROM, "True if the game video is running in high-def.");
    com_wideScreen = Dvar_RegisterBool(
        "wideScreen", true, DVAR_ROM, "True if the game video is running in 16x9 aspect, false if 4x3.");
    Dvar_AddConfigFlags(Dvar_RegisterBool("cin_firstRunDone", false, DVAR_ARCHIVE,
                            "Set to true if the game as completed it's first run. Used to determine if certain intro "
                            "movies are skippable."),
        DVAR_CONFIG_MACHINE);
    Dvar_RegisterBool("cin_skipAllMovies", false, DVAR_ROM, "Skip all movies (except the unskippable ones).");
    version = Dvar_RegisterString("version", "SUQOS: Consolation 1.0 build " __DATE__ " " __TIME__ " win-x64", DVAR_ROM, "Game version");
    Dvar_RegisterString("shortversion", "1.0", DVAR_SERVERINFO | DVAR_ROM, "Short game version");

    if (loc_language)
        Dvar_SetInt(loc_language, Win_GetLocalizationLanguage());
}

bool __cdecl Com_LogFileOpen()
{
    return logfile != 0;
}

#include <script/scr_memorytree.h>
#include <universal/assertive.h>
#include <Windows.h>
#include <mutex>

