#include <qcommon/com_main.h>
#include <universal/q_shared.h>
#include "win_configure.h"
#include "win_local.h"
#include <qcommon/com_playerprofile.h>
#include "win_localize.h"

#include <errno.h>
#include <crtdbg.h>
#include <float.h>
#include <fcntl.h>
#include <stdio.h>
#include <direct.h>
#include <io.h>
#include <conio.h>

#include <Windows.h>
#include <tlhelp32.h>
#include <shlobj.h>


#include <qcommon/qcommon.h>
#include <qcommon/cmd.h>
#include <qcommon/threads.h>

#include <universal/com_memory.h>
#include <universal/q_parse.h>
#include <universal/timing.h>


void __cdecl FixWindowsDesktop();

static char sys_processSemaphoreFile[0x20];

void __cdecl Sys_NormalExit()
{
	DeleteFileA(sys_processSemaphoreFile);
}

static void Sys_FatalErrorCleanup(const char *error)
{

	char errorPath[MAX_PATH];
	Com_sprintf(errorPath, sizeof(errorPath), "%s/SUQOS_error.txt", Sys_ReportPath());
	if (FILE *errorFile = fopen(errorPath, "a"))
	{
		fprintf(errorFile, "%s\n", error);
		MEMORYSTATUSEX memory{};
		memory.dwLength = sizeof(memory);
		if (GlobalMemoryStatusEx(&memory))
			fprintf(errorFile, "memory left: %llu MB, with the page file %llu MB\n", memory.ullAvailPhys >> 20, memory.ullAvailPageFile >> 20);
		Sys_WriteCallerStack(errorFile);
		fclose(errorFile);
	}

}

void __cdecl Sys_OutOfMemErrorInternal(const char* filename, int line)
{
	char location[MAX_PATH];
	Com_sprintf(location, sizeof(location), "OUT_OF_SYSTEM_MEMORY: %s,%d", filename, line);
	Sys_FatalErrorCleanup(location);
	const char *title = Win_LocalizeRef("WIN_OUT_OF_MEM_TITLE");
	const char *body = Win_LocalizeRef("WIN_OUT_OF_MEM_BODY");
	Sys_MessageBox(body, title, MB_ICONERROR, 0);
	_exit(-1);
}

void Sys_Error(const char *error, ...)
{
	Sys_EnterCriticalSection(CRITSECT_FATAL_ERROR);

	char string[4096];
	va_list va;
	va_start(va, error);
	_vsnprintf(string, sizeof(string), Win_LocalizeRef(error), va);
	va_end(va);
	string[sizeof(string) - 1] = 0;
	Sys_FatalErrorCleanup(string);

	ShowCursor(TRUE);
	FixWindowsDesktop();

	Sys_MessageBox(string, Win_LocalizeRef("WIN_ERROR"), MB_TOPMOST | MB_ICONERROR, 0);
	Sys_SuspendOtherThreads();
	_exit(-1);
}

void __cdecl Sys_Print(const char *msg)
{
	OutputDebugStringA(msg);
}

#include <DbgHelp.h>
#include <qcommon/com_playerprofile.h>
#include <universal/assertive.h>
#include <cstdarg>
#include <universal/com_files.h>
#pragma comment(lib, "dbghelp.lib")

static SRWLOCK s_crashReportLock = SRWLOCK_INIT;
static bool s_crashSymbolsLoaded;

static void Sys_LoadCrashSymbols()
{
	if (s_crashSymbolsLoaded)
		return;
	SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
	SymInitialize(GetCurrentProcess(), NULL, TRUE);
	s_crashSymbolsLoaded = true;
}

static void Sys_WriteAddress(FILE *fp, int index, DWORD64 address)
{
	HANDLE process = GetCurrentProcess();
	char symBuffer[sizeof(SYMBOL_INFO) + 256]{};
	SYMBOL_INFO *symbol = (SYMBOL_INFO *)symBuffer;
	symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
	symbol->MaxNameLen = 255;
	IMAGEHLP_LINE64 line{ sizeof(IMAGEHLP_LINE64) };
	DWORD lineDisplacement;

	const char *name = SymFromAddr(process, address, NULL, symbol) ? symbol->Name : "?";
	if (SymGetLineFromAddr64(process, address, &lineDisplacement, &line))
		fprintf(fp, "%2d %s  %s(%u)\n", index, name, line.FileName, (unsigned)line.LineNumber);
	else
		fprintf(fp, "%2d %s  [%llx]\n", index, name, (unsigned long long)address);
}

static void Sys_WriteStack(FILE *fp, HANDLE thread, CONTEXT context, int skip, int maxFrames)
{
	HANDLE process = GetCurrentProcess();
	Sys_LoadCrashSymbols();

	STACKFRAME64 frame{};
	frame.AddrPC.Offset = context.Rip;
	frame.AddrPC.Mode = AddrModeFlat;
	frame.AddrFrame.Offset = context.Rbp;
	frame.AddrFrame.Mode = AddrModeFlat;
	frame.AddrStack.Offset = context.Rsp;
	frame.AddrStack.Mode = AddrModeFlat;

	for (int i = -skip; i < maxFrames && StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, &context, NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL); ++i)
	{
		if (i < 0)
			continue;
		Sys_WriteAddress(fp, i, frame.AddrPC.Offset);
	}
}

void Sys_WriteAddresses(FILE *fp, void *const *addresses, int count)
{
	AcquireSRWLockExclusive(&s_crashReportLock);
	Sys_LoadCrashSymbols();
	for (int i = 0; i < count; ++i)
		Sys_WriteAddress(fp, i, (DWORD64)addresses[i]);
	ReleaseSRWLockExclusive(&s_crashReportLock);
}

void Sys_WriteCallerStack(FILE *fp)
{
	CONTEXT context;
	RtlCaptureContext(&context);
	AcquireSRWLockExclusive(&s_crashReportLock);
	Sys_WriteStack(fp, GetCurrentThread(), context, 2, 24);
	ReleaseSRWLockExclusive(&s_crashReportLock);
}

static void Sys_WriteCrashReport(const char *header, EXCEPTION_POINTERS *info)
{
	AcquireSRWLockExclusive(&s_crashReportLock);
	// No va() here: what it uses may be the reason for the crash.
	char path[MAX_PATH];
	Com_sprintf(path, sizeof(path), "%s/SUQOS_crash.txt", Sys_ReportPath());
	FILE *fp = fopen(path, "w");
	if (!fp)
	{
		ReleaseSRWLockExclusive(&s_crashReportLock);
		return;
	}

	fprintf(fp, "%s\n", header);
	fprintf(fp, "Thread %lu%s\n", GetCurrentThreadId(), Sys_IsMainThread() ? " (main)" : "");
	fprintf(fp, "Exception 0x%08X at %p\n", info->ExceptionRecord->ExceptionCode, info->ExceptionRecord->ExceptionAddress);
	if (info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && info->ExceptionRecord->NumberParameters >= 2)
		fprintf(fp, "%s address %llx\n", info->ExceptionRecord->ExceptionInformation[0] ? "Writing" : "Reading", (unsigned long long)info->ExceptionRecord->ExceptionInformation[1]);

	Sys_WriteStack(fp, GetCurrentThread(), *info->ContextRecord, 0, 64);
	fclose(fp);
	ReleaseSRWLockExclusive(&s_crashReportLock);
}

inline static LONG WINAPI Sys_X64CrashHandler(EXCEPTION_POINTERS *info)
{
	Sys_WriteCrashReport("Unhandled exception", info);
	return EXCEPTION_CONTINUE_SEARCH;
}

static LONG WINAPI Sys_FirstChanceCrashHandler(EXCEPTION_POINTERS *info)
{
	static volatile LONG s_reported;
	switch (info->ExceptionRecord->ExceptionCode)
	{
	case EXCEPTION_ACCESS_VIOLATION:
	case EXCEPTION_ILLEGAL_INSTRUCTION:
	case EXCEPTION_PRIV_INSTRUCTION:
	case EXCEPTION_INT_DIVIDE_BY_ZERO:
	case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
	case EXCEPTION_DATATYPE_MISALIGNMENT:
	case EXCEPTION_IN_PAGE_ERROR:
		if (!InterlockedExchange(&s_reported, 1))
			Sys_WriteCrashReport("First-chance exception (written before any handler ran)", info);
		break;
	case EXCEPTION_STACK_OVERFLOW:

		Sys_WriteCrashReport("Stack overflow (first chance)", info);
		break;
	default:
		break;
	}
	return EXCEPTION_CONTINUE_SEARCH;
}

void Sys_ReserveCrashStack()
{
	ULONG guarantee = 64 * 1024;
	SetThreadStackGuarantee(&guarantee);
}

static bool s_unattended;

static int __cdecl Sys_UnattendedCrtReport(int reportType, char *message, int *returnValue)
{
	char errorPath[MAX_PATH];
	Com_sprintf(errorPath, sizeof(errorPath), "%s/SUQOS_error.txt", Sys_ReportPath());
	if (FILE *errorFile = fopen(errorPath, "a"))
	{
		fprintf(errorFile, "CRT %s: %s\n", reportType == _CRT_WARN ? "warning" : reportType == _CRT_ERROR ? "error" : "assert",
		        message ? message : "");
		fclose(errorFile);
	}
	if (reportType == _CRT_WARN)
	{
		*returnValue = 0;
		return TRUE;
	}

	CONTEXT context{};
	RtlCaptureContext(&context);
	EXCEPTION_RECORD record{};
	record.ExceptionAddress = (void *)context.Rip;
	EXCEPTION_POINTERS pointers{ &record, &context };
	Sys_WriteCrashReport(va("CRT %s: %s", reportType == _CRT_ERROR ? "error" : "assert", message ? message : ""), &pointers);
	if (!s_unattended)
		return FALSE;
	TerminateProcess(GetCurrentProcess(), 3);
	return TRUE;
}

static void Sys_InitUnattendedReports(const char *cmdLine)
{
	s_unattended = cmdLine && I_stristr(cmdLine, "+unattended");
	_CrtSetReportHook2(_CRT_RPTHOOK_INSTALL, Sys_UnattendedCrtReport);
	if (!s_unattended)
		return;
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
}

static bool Win_IsGameFolder(const char *folder)
{
	char path[MAX_PATH];
	if (!*folder || strlen(folder) > 200)
		return false;
	for (const char *file : { "zone\\configuration_mp.ff", "main\\bxpack001.bin" })
	{
		Com_sprintf(path, sizeof(path), "%s\\%s", folder, file);
		const DWORD attributes = GetFileAttributesA(path);
		if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY))
			return false;
	}
	return true;
}

static bool Win_GetGameFolderFile(char *path, size_t size)
{
	const char *home = Sys_DefaultHomePath();
	if (!home || !*home)
		return false;
	Com_sprintf(path, (int)size, "%s\\game_folder.ini", home);
	return true;
}

static bool Win_PickGameFolder(char *folder)
{
	const bool hasOle = SUCCEEDED(OleInitialize(nullptr));
	bool isFound = false;
	const char *text = "Pick the folder of Quantum of Solace (the one with JB_LiveEngine_s.exe in it).";
	while (!isFound)
	{
		BROWSEINFOA info{};
		info.lpszTitle = text;
		info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_NONEWFOLDERBUTTON;
		LPITEMIDLIST item = SHBrowseForFolderA(&info);
		if (!item)
			break;
		isFound = SHGetPathFromIDListA(item, folder) && Win_IsGameFolder(folder);
		CoTaskMemFree(item);
		text = "That folder has no zone\\configuration_mp.ff and main\\bxpack001.bin in it. Pick the folder of Quantum of Solace, or Cancel.";
	}
	if (hasOle)
		OleUninitialize();
	return isFound;
}

static bool Win_FindGameFolder(const char *cmdLine)
{
	char folder[MAX_PATH]{};
	char remembered[MAX_PATH]{};
	char file[MAX_PATH]{};
	if (strstr(cmdLine, "fs_basepath "))
		return true;
	const bool hasFile = Win_GetGameFolderFile(file, sizeof(file));
	if (hasFile)
		GetPrivateProfileStringA("game", "folder", "", remembered, sizeof(remembered), file);

	I_strncpyz(folder, Sys_Cwd(), sizeof(folder));
	if (!Win_IsGameFolder(folder))
	{
		const DWORD length = GetModuleFileNameA(nullptr, folder, sizeof(folder));
		char *end = length < sizeof(folder) ? strrchr(folder, '\\') : nullptr;
		*(end ? end : folder) = 0;
	}
	if (!Win_IsGameFolder(folder))
		I_strncpyz(folder, remembered, sizeof(folder));
	if (!Win_IsGameFolder(folder))
	{

		if (s_unattended || !Win_PickGameFolder(folder))
			return false;
	}
	if (!SetCurrentDirectoryA(folder))
		return false;
	if (hasFile && I_stricmp(folder, remembered))
		WritePrivateProfileStringA("game", "folder", folder, file);
	return true;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
	Sys_ReserveCrashStack();
	Sys_InitUnattendedReports(lpCmdLine);
	SetUnhandledExceptionFilter(Sys_X64CrashHandler);
	AddVectoredExceptionHandler(1, Sys_FirstChanceCrashHandler);

	Sys_InitializeCriticalSections();
	Sys_InitMainThread();

	const bool hasGameFolder = Win_FindGameFolder(lpCmdLine);
	if (!hasGameFolder || !Win_InitLocalization(nullptr))
	{
		const char *msg = hasGameFolder ? "Could not load zone\\english\\localization.txt from the folder of Quantum of Solace."
			: "SUQOS needs the files of Quantum of Solace (maps, models, sounds). Start it again and pick their folder.";
		Sys_MessageBox(msg, "SUQOS - Fatal Error", MB_ICONERROR, 0);
		return 0;
	}

	Com_InitParse();
	Dvar_Init();
	InitTiming();
	Sys_FindInfo();
	// A copy: the parser writes into it, and lpCmdLine lies in what GetCommandLineA gives.
	static char commandLine[1024];
	I_strncpyz(commandLine, lpCmdLine, sizeof(commandLine));
	return qos::Com_Main(hInstance, commandLine);
}

static int s_messageBoxMode;

bool Com_IsUnattended()
{
	if (!s_messageBoxMode)
		s_messageBoxMode = I_stristr(GetCommandLineA(), "+unattended") ? 2 : 1;
	return s_messageBoxMode != 1;
}

int __cdecl Sys_MessageBox(const char *text, const char *caption, uint32_t type, int defaultResult)
{
	if (Com_IsUnattended())
		return defaultResult;
	type |= MB_SETFOREGROUND | MB_SYSTEMMODAL;
	if (!Win_IsChineseLocalization())
		return MessageBoxA(GetActiveWindow(), text, caption, type);
	wchar_t wideText[1024];
	wchar_t wideCaption[256];
	if (!MultiByteToWideChar(936, 0, text, -1, wideText, ARRAY_COUNT(wideText)))
		wideText[ARRAY_COUNT(wideText) - 1] = 0;
	if (!MultiByteToWideChar(936, 0, caption, -1, wideCaption, ARRAY_COUNT(wideCaption)))
		wideCaption[ARRAY_COUNT(wideCaption) - 1] = 0;
	return MessageBoxW(GetActiveWindow(), wideText, wideCaption, type);
}

extern "C" __declspec(dllexport) DWORD NvOptimusEnablement = 1;
extern "C" __declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 1;
