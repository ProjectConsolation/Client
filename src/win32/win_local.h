#pragma once

#if defined (_MSC_VER) && (_MSC_VER >= 1200)
#pragma warning(disable : 4201)
#pragma warning( push )
#endif

#if defined (_MSC_VER) && (_MSC_VER >= 1200)
#pragma warning( pop )
#endif

#ifndef _XBOX
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>

#include <winsock.h>
#include <wsipx.h>
#endif
#include <qcommon/qcommon.h>

struct msg_t;

#ifndef _XBOX

#endif

#ifndef _XBOX
typedef struct
{
	HINSTANCE		reflib_library;
	qboolean		reflib_active;

	HWND			hWnd;
	HINSTANCE		hInstance;
	qboolean		activeApp;
	qboolean		isMinimized;
	qboolean		recenterMouse;

	OSVERSIONINFO	osversion;

	unsigned		sysMsgTime;
} WinVars_t;

#endif

struct SysInfo
{
	double cpuGHz;
	double configureGHz;
	int logicalCpuCount;
	int physicalCpuCount;
	int sysMB;
	int sysMBUncapped;
	char gpuDescription[512];
	char gpuDriver[512];
	uint32_t videoMemoryMB;
	uint32_t gpuDeviceId;
	uint32_t gpuDriverVersionHigh;
	uint32_t gpuDriverVersionLow;
	uint32_t gpuVendorId;
	bool SSE;
	char cpuVendor[13];
	char cpuName[49];
};
static_assert(sizeof(SysInfo) == 0x478);
static_assert(offsetof(SysInfo, sysMBUncapped) == 0x1C && offsetof(SysInfo, gpuDriver) == 0x220);
static_assert(offsetof(SysInfo, videoMemoryMB) == 0x420 && offsetof(SysInfo, gpuVendorId) == 0x430);
static_assert(offsetof(SysInfo, SSE) == 0x434 && offsetof(SysInfo, cpuName) == 0x442);

#define	MAX_QUED_EVENTS		256
#define	MASK_QUED_EVENTS	( MAX_QUED_EVENTS - 1 )

#if defined(_WIN32)
extern _RTL_CRITICAL_SECTION s_criticalSections[];
#else
extern std::mutex s_criticalSections[];
#endif

enum CriticalSection : int
{
	CRITSECT_CONSOLE = 0x0,
	CRITSECT_DEBUG_SOCKET = 0x1,
	CRITSECT_COM_ERROR = 0x2,
	CRITSECT_STATMON = 0x3,
	CRITSECT_DEBUG_LINE = 0x4,
	CRITSECT_ALLOC_MARK = 0x4,
	CRITSECT_MARK_FRAGMENTS = 0x5,
	CRITSECT_STREAMED_SOUND = 0x6,
	CRITSECT_FAKELAG = 0x7,
	CRITSECT_CLIENT_MESSAGE = 0x8,
	CRITSECT_CLIENT_CMD = 0x9,
	CRITSECT_DOBJ_ALLOC = 0xA,
	CRITSECT_START_SERVER = 0xB,
	CRITSECT_XANIM_ALLOC = 0xC,
	CRITSECT_KEY_BINDINGS = 0xD,
	CRITSECT_FX_VIS = 0xE,
	CRITSECT_SERVER_MESSAGE = 0xF,
	CRITSECT_SCRIPT_STRING = 0x10,
	CRITSECT_RD_BUFFER = 0x11,
	CRITSECT_SYS_EVENT_QUEUE = 0x12,
	CRITSECT_GPU_FENCE = 0x13,
	CRITSECT_FATAL_ERROR = 0x14,
	CRITSECT_PHYSICS = 0x15,
	CRITSECT_LIVE = 0x16,
	CRITSECT_AUDIO_PHYSICS = 0x17,
	CRITSECT_LSP = 0x18,
	CRITSECT_CINEMATIC = 0x19,
	CRITSECT_CINEMATIC_TARGET_CHANGE = 0x1A,
	CRITSECT_CINEMATIC_TARGET_CHANGE_BACKEND = 0x1B,
	CRITSECT_CINEMATIC_STATUS = 0x1C,
	CRITSECT_CINEMATIC_SERVER = 0x1D,
	CRITSECT_STREAM_CACHE = 0x1E,

	CRITSECT_MEMORY_TREE = 0x1F,
	CRITSECT_ASSERT = 0x20,
	CRITSECT_SCRIPT_DEBUGGER_ALLOC = 0x21,
	CRITSECT_MISSING_ASSET = 0x22,
	CRITSECT_FX_ALLOC = 0x23,
	CRITSECT_CBUF = 0x24,
	CRITSECT_SUSPEND_THREADS = 0x25,
	CRITSECT_UNKNOWN_38 = 0x26,
	CRITSECT_UNKNOWN_39 = 0x27,
	CRITSECT_ERROR_MESSAGE = 0x28,
	CRITSECT_SOUND_UPDATE = 0x29,
	CRITSECT_MODEL_LIGHTING = 0x2A,

	CRITSECT_COUNT = 0x2B,
};
static_assert(CRITSECT_COUNT == 43);

struct TempPriority
{
    void *threadHandle;
    int oldPriority;
};
static_assert(sizeof(TempPriority) == 0x10);

struct FastCriticalSection
{
	volatile uint32_t readCount;
	volatile uint32_t writeCount;
	TempPriority tempPriority;
};
static_assert(sizeof(FastCriticalSection) == 0x18);
static_assert(offsetof(FastCriticalSection, tempPriority) == 0x8);

void Sys_InitializeCriticalSections();
void Sys_EnterCriticalSection(int critSect);
void Sys_LeaveCriticalSection(int critSect);

int __cdecl Sys_MessageBox(const char *text, const char *caption, uint32_t type, int defaultResult);

bool Com_IsUnattended();

void Sys_Error(const char *error, ...);

void __cdecl Sys_OutOfMemErrorInternal(const char* filename, int line);
void __cdecl Sys_NormalExit();

void __cdecl Sys_Print(const char *msg);

void __cdecl Sys_Mkdir(const char *path);
char **__cdecl Sys_ListFiles(
	const char *directory,
	const char *extension,
	const char *filter,
	int *numfiles,
	int wantsubs);

int __cdecl Sys_DirectoryHasContents(const char *directory);
char *__cdecl Sys_Cwd();

const char *__cdecl Sys_DefaultHomePath();
const char *Sys_ReportPath();
void Sys_WriteCallerStack(FILE *fp);

char *__cdecl Sys_DefaultInstallPath();

extern SysInfo sys_info;
