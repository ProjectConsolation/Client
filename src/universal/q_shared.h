#pragma once

#define PLAYER_STATS_SIZE 0x8000
#define PLAYER_DATA_SIZE 0x7FFC

#define STAT_PACKET_SIZE 1238
#define STAT_PACKET_COUNT(size) (((size) + STAT_PACKET_SIZE - 1) / STAT_PACKET_SIZE)
#define STAT_PACKET_ALL ((1u << STAT_PACKET_COUNT(PLAYER_STATS_SIZE)) - 1)
static_assert(STAT_PACKET_ALL == 0x7FFFFFF);

#ifdef _WIN32
#pragma warning(disable : 4018)

#pragma warning(disable : 4100)

#pragma warning(disable : 4125)
#pragma warning(disable : 4127)

#ifndef SUQOS_FLOAT_AUDIT
#pragma warning(disable : 4244)
#endif
#pragma warning(disable : 4284)

#pragma warning(disable : 4310)
#pragma warning(disable : 4514)
#pragma warning(disable : 4710)
#pragma warning(disable : 4711)
#pragma warning(disable : 4786)
#endif

#include <universal/assertive.h>

#define static_assert_x86(...) static_assert(true)

#include <cstdint>
#include <cstddef>
#include <cstring>

#define CONTXTCMD_HUDICON_PTR_BYTES (2 * sizeof(void *))
#define CONTXTCMD_HUDICON_LEN (3 + CONTXTCMD_HUDICON_PTR_BYTES)

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <setjmp.h>
#include <time.h>
#include <ctype.h>
#include <cfloat>
#include <cstdint>

#if (defined _M_IX86 || defined __i386__) && !defined __sun__  && !defined __LCC__
#define id386	1
#else
#define id386	0
#endif

#define	QDECL

#ifdef WIN32

#define	MAC_STATIC

#undef QDECL
#define	QDECL	__cdecl

#define PRODUCT_NAME    "SUQOS"
#define PRODUCT_VERSION "1.0"

#define PROTOCOL_SHORT_VERSION "1.2"

#define GAME_WINDOW_CLASS    "CODO"
#define GAME_WINDOW_TITLE    "SUQOS"
#define SPLASH_WINDOW_TITLE  "SUQOS"
#define CONSOLE_WINDOW_TITLE "SUQOS"

#define	CPUSTRING	"win-x64"

#define	PITCH				0
#define	YAW					1
#define	ROLL				2

#define ID_INLINE __inline

inline __int16 __cdecl ShortSwap(__int16 l);
int __cdecl LongSwap(int l);

#define LittleShort
#define LittleLong

#define LittleFloat

#define	PATH_SEP '\\'

#endif

#define PI_DIV_180		0.017453292519943295769236907684886f
#define INV_PI_DIV_180	57.295776f

#define DEG2RAD( a ) ( ( (a) * PI_DIV_180 ) )
#define RAD2DEG( a ) ( ( (a) * INV_PI_DIV_180 ) )

typedef unsigned long		ulong;
typedef unsigned short		word;

typedef unsigned char 		byte;

typedef const char* LPCSTR;

typedef enum { qfalse, qtrue }	qboolean;
#define	qboolean	int

typedef int		qhandle_t;
typedef int		thandle_t;
typedef int		fxHandle_t;
typedef int		sfxHandle_t;
typedef intptr_t	fileHandle_t;
typedef int		clipHandle_t;

#define MAX_CONFIGSTRINGS 12761

#define MAX_OBJECTIVES 32

#define CS_WEAPONFILES_COUNT 1700

#if (CS_MAX) > MAX_CONFIGSTRINGS
#error overflow: (CS_MAX) > MAX_CONFIGSTRINGS
#endif

#define MAX_GAMESTATE_CHARS 0x20000
typedef struct
{
	int stringOffsets[MAX_CONFIGSTRINGS];
	char stringData[MAX_GAMESTATE_CHARS];
	int dataCount;
} gameState_t;

#define ptype_int intptr_t

#ifndef NULL
#define NULL ((void *)0)
#endif

#define	MAX_QINT			0x7fffffff
#define	MIN_QINT			(-MAX_QINT-1)

#define	PITCH				0
#define	YAW					1
#define	ROLL				2

#define	MAX_STRING_CHARS	1024
#define	MAX_STRING_TOKENS	256
#define	MAX_TOKEN_CHARS		1024

#define	MAX_INFO_STRING		1024
#define	MAX_INFO_KEY		1024
#define	MAX_INFO_VALUE		1024

#define	BIG_INFO_STRING		8192
#define	BIG_INFO_KEY		8192
#define	BIG_INFO_VALUE		8192

#define	MAX_QPATH			64
#define	MAX_OSPATH			260

#define	MAX_NAME_LENGTH		32

#define	MAX_GENTITIES		(2048)

#define ENTITYNUM_WORLD (MAX_GENTITIES - 2)
#define ENTITYNUM_NONE (MAX_GENTITIES - 1)

typedef enum {
	EXEC_NOW,

	EXEC_INSERT,
	EXEC_APPEND
} cbufExec_t;

#define	MAX_MAP_AREA_BYTES		32

#define LS_STYLES_START			0
#define LS_NUM_STYLES			32
#define	LS_SWITCH_START			(LS_STYLES_START+LS_NUM_STYLES)
#define LS_NUM_SWITCH			32
#define MAX_LIGHT_STYLES		64

typedef enum {
	PRINT_ALL,
	PRINT_DEVELOPER,
	PRINT_WARNING,
	PRINT_ERROR
} printParm_t;

#define PROP_GAP_WIDTH			2

#define PROP_SPACE_WIDTH		4
#define PROP_HEIGHT				16

#define PROP_TINY_SIZE_SCALE	1
#define PROP_SMALL_SIZE_SCALE	1
#define PROP_BIG_SIZE_SCALE		1
#define PROP_GIANT_SIZE_SCALE	2

#define PROP_TINY_HEIGHT		10
#define PROP_GAP_TINY_WIDTH		1
#define PROP_SPACE_TINY_WIDTH	3

#define PROP_BIG_HEIGHT			24
#define PROP_GAP_BIG_WIDTH		3
#define PROP_SPACE_BIG_WIDTH	6

#define BLINK_DIVISOR			600
#define PULSE_DIVISOR			75

#define UI_LEFT			0x00000000
#define UI_CENTER		0x00000001
#define UI_RIGHT		0x00000002
#define UI_FORMATMASK	0x00000007
#define UI_SMALLFONT	0x00000010
#define UI_BIGFONT		0x00000020
#define UI_GIANTFONT	0x00000040
#define UI_DROPSHADOW	0x00000800
#define UI_BLINK		0x00001000
#define UI_INVERSE		0x00002000
#define UI_PULSE		0x00004000
#define UI_UNDERLINE	0x00008000
#define UI_TINYFONT		0x00010000

#define CIN_system	1
#define CIN_loop	2
#define	CIN_hold	4
#define CIN_silent	8
#define CIN_shader	16

void I_strncat(char* dest, int size, const char* src);
void I_strncpyz(char* dest, const char* src, int destsize);

int I_stricmp(const char* s0, const char* s1);
int I_strnicmp(const char* s0, const char* s1, int n);
const char *__cdecl I_stristr(const char *s0, const char *substr);

bool I_islower(int c);
bool I_isupper(int c);

int I_iscsym(int c);

int __cdecl I_stricmpwild(const char *wild, const char *s);

char *__cdecl I_strlwr(char *s);

inline float I_fmin(float a, float b) { return a < b ? a : b; }
inline float I_fmax(float a, float b) { return a > b ? a : b; }

inline float I_fclamp(float val, float min, float max) { return I_fmax(min, I_fmin(max, val)); }

#undef MAKEWORD
#undef MAKELONG
#undef LOWORD
#undef HIWORD
#undef LOBYTE
#undef HIBYTE

#if defined(__GNUC__)
typedef          long long ll;
typedef unsigned long long ull;
#define __int64 long long
#define __int32 int
#define __int16 short
#define __int8  char
#define MAKELL(num) num ## LL
#define FMT_64 "ll"
#elif defined(_MSC_VER)
typedef          __int64 ll;
typedef unsigned __int64 ull;
#define MAKELL(num) num ## i64
#define FMT_64 "I64"
#elif defined (__BORLANDC__)
typedef          __int64 ll;
typedef unsigned __int64 ull;
#define MAKELL(num) num ## i64
#define FMT_64 "L"
#else
#error "unknown compiler"
#endif
typedef uint32_t uint;
typedef unsigned char uchar;
typedef unsigned short ushort;
typedef unsigned long ulong;

typedef   signed char   int8;
typedef   signed char   sint8;
typedef unsigned char   uint8;
typedef          short  int16;
typedef   signed short  sint16;
typedef unsigned short  uint16;
typedef __int32				int32;
typedef unsigned __int32 uint32;
typedef signed long			sint32;
typedef ll              int64;
typedef ll              sint64;
typedef ull             uint64;

#define _BYTE  uint8
#define _WORD  uint16
#define _DWORD uint32
#define _QWORD uint64
#if !defined(_MSC_VER)
#define _LONGLONG __int128
#endif

#ifndef M_PI
#define M_PI		3.14159265358979323846
#endif

#define M_PI_HALF (M_PI / 2.0)

#define LAST_IND(x,part_type)    (sizeof(x)/sizeof(part_type) - 1)
#if defined(__BYTE_ORDER) && __BYTE_ORDER == __BIG_ENDIAN
#  define LOW_IND(x,part_type)   LAST_IND(x,part_type)
#  define HIGH_IND(x,part_type)  0
#else
#  define HIGH_IND(x,part_type)  LAST_IND(x,part_type)
#  define LOW_IND(x,part_type)   0
#endif

#define BYTEn(x, n)   (*((_BYTE*)&(x)+n))
#define WORDn(x, n)   (*((_WORD*)&(x)+n))
#define DWORDn(x, n)  (*((_DWORD*)&(x)+n))

#define LOBYTE(x)  BYTEn(x,LOW_IND(x,_BYTE))
#define LOWORD(x)  WORDn(x,LOW_IND(x,_WORD))
#define LODWORD(x) DWORDn(x,LOW_IND(x,_DWORD))
#define HIBYTE(x)  BYTEn(x,HIGH_IND(x,_BYTE))
#define HIWORD(x)  WORDn(x,HIGH_IND(x,_WORD))
#define HIDWORD(x) DWORDn(x,HIGH_IND(x,_DWORD))
#define BYTE1(x)   BYTEn(x,  1)
#define BYTE2(x)   BYTEn(x,  2)
#define BYTE3(x)   BYTEn(x,  3)
#define BYTE4(x)   BYTEn(x,  4)
#define BYTE5(x)   BYTEn(x,  5)
#define BYTE6(x)   BYTEn(x,  6)
#define BYTE7(x)   BYTEn(x,  7)
#define BYTE8(x)   BYTEn(x,  8)
#define BYTE9(x)   BYTEn(x,  9)
#define BYTE10(x)  BYTEn(x, 10)
#define BYTE11(x)  BYTEn(x, 11)
#define BYTE12(x)  BYTEn(x, 12)
#define BYTE13(x)  BYTEn(x, 13)
#define BYTE14(x)  BYTEn(x, 14)
#define BYTE15(x)  BYTEn(x, 15)
#define WORD1(x)   WORDn(x,  1)
#define WORD2(x)   WORDn(x,  2)
#define WORD3(x)   WORDn(x,  3)
#define WORD4(x)   WORDn(x,  4)
#define WORD5(x)   WORDn(x,  5)
#define WORD6(x)   WORDn(x,  6)
#define WORD7(x)   WORDn(x,  7)

#define SBYTEn(x, n)   (*((int8*)&(x)+n))
#define SWORDn(x, n)   (*((int16*)&(x)+n))
#define SDWORDn(x, n)  (*((int32*)&(x)+n))

#define SLOBYTE(x)  SBYTEn(x,LOW_IND(x,int8))
#define SLOWORD(x)  SWORDn(x,LOW_IND(x,int16))
#define SLODWORD(x) SDWORDn(x,LOW_IND(x,int32))
#define SHIBYTE(x)  SBYTEn(x,HIGH_IND(x,int8))
#define SHIWORD(x)  SWORDn(x,HIGH_IND(x,int16))
#define SHIDWORD(x) SDWORDn(x,HIGH_IND(x,int32))
#define SBYTE1(x)   SBYTEn(x,  1)
#define SBYTE2(x)   SBYTEn(x,  2)
#define SBYTE3(x)   SBYTEn(x,  3)
#define SBYTE4(x)   SBYTEn(x,  4)
#define SBYTE5(x)   SBYTEn(x,  5)
#define SBYTE6(x)   SBYTEn(x,  6)
#define SBYTE7(x)   SBYTEn(x,  7)
#define SBYTE8(x)   SBYTEn(x,  8)
#define SBYTE9(x)   SBYTEn(x,  9)
#define SBYTE10(x)  SBYTEn(x, 10)
#define SBYTE11(x)  SBYTEn(x, 11)
#define SBYTE12(x)  SBYTEn(x, 12)
#define SBYTE13(x)  SBYTEn(x, 13)
#define SBYTE14(x)  SBYTEn(x, 14)
#define SBYTE15(x)  SBYTEn(x, 15)
#define SWORD1(x)   SWORDn(x,  1)
#define SWORD2(x)   SWORDn(x,  2)
#define SWORD3(x)   SWORDn(x,  3)
#define SWORD4(x)   SWORDn(x,  4)
#define SWORD5(x)   SWORDn(x,  5)
#define SWORD6(x)   SWORDn(x,  6)
#define SWORD7(x)   SWORDn(x,  7)

#define __SPAIR16__(high, low)  (((int16)  (high) <<  8) | (uint8) (low))
#define __SPAIR32__(high, low)  (((int32)  (high) << 16) | (uint16)(low))
#define __SPAIR64__(high, low)  (((int64)  (high) << 32) | (uint32)(low))
#define __SPAIR128__(high, low) (((int128) (high) << 64) | (uint64)(low))
#define __PAIR16__(high, low)   (((uint16) (high) <<  8) | (uint8) (low))
#define __PAIR32__(high, low)   (((uint32) (high) << 16) | (uint16)(low))
#define __PAIR64__(high, low)   (((uint64) (high) << 32) | (uint32)(low))
#define __PAIR128__(high, low)  (((uint128)(high) << 64) | (uint64)(low))

void Com_Memset(void* dest, const int val, const size_t count);
__declspec(noinline) void Com_Memcpy(void* dest, const void* src, const size_t count);

char* QDECL va(const char* format, ...);

enum DvarType
{
	DVAR_TYPE_BOOL = 0x0,
	DVAR_TYPE_FLOAT = 0x1,
	DVAR_TYPE_FLOAT_2 = 0x2,
	DVAR_TYPE_FLOAT_3 = 0x3,
	DVAR_TYPE_FLOAT_4 = 0x4,
	DVAR_TYPE_INT = 0x5,
	DVAR_TYPE_ENUM = 0x6,
	DVAR_TYPE_STRING = 0x7,
	DVAR_TYPE_COLOR = 0x8,
	DVAR_TYPE_COUNT = 0xA,
};

// The values of the DLL (docs/DVARS.md).
enum DvarFlags : uint32_t
{
	DVAR_NOFLAG             = 0x0,
	DVAR_ARCHIVE            = 0x1,
	DVAR_USERINFO           = 0x2,
	DVAR_SERVERINFO         = 0x4,
	DVAR_SYSTEMINFO         = 0x8,
	DVAR_INIT               = 0x10,
	DVAR_LATCH              = 0x20,
	DVAR_ROM                = 0x40,
	DVAR_CHEAT              = 0x80,
	DVAR_CODINFO            = 0x100,
	DVAR_CHANGEABLE_RESET   = 0x200,
	DVAR_SCRIPTINFO         = 0x400,
	DVAR_SAVED              = 0x1000,
	DVAR_EXTERNAL           = 0x4000,
	DVAR_AUTOEXEC           = 0x8000,

	DVAR_TEMP               = 0x10000,
	DVAR_INTERNAL           = 0x20000,
	DVAR_CODE_SET           = 0x40000,
};

union DvarValue
{
	DvarValue() = default;
	constexpr DvarValue(int i) : integer(i)
	{
	}
	DvarValue(bool b)
	{
		enabled = b;
	}
	DvarValue(float f)
	{
		value = f;
	}
	DvarValue(const char *str)
	{
		string = str;
	}
	DvarValue(char *str)
	{
		string = str;
	}
    bool enabled;
    int integer;
    uint32_t unsignedInt;
    float value;
    float vector[4];
    const char *string;
    byte color[4];
};
struct DvarLimits_Enumeration
{
	int stringCount;
	const char** strings;
};
struct DvarLimits_Integer
{
	int min;
	int max;
};
struct DvarLimits_Value
{
	float min;
	float max;
};
struct DvarLimits_Vector
{
	float min;
	float max;
};
union DvarLimits
{
	DvarLimits_Enumeration enumeration;
	DvarLimits_Integer integer;
	DvarLimits_Value value;
	DvarLimits_Vector vector;
};

struct dvar_s {
	const char *name;
	uint32_t flags;
	byte type;
	bool modified;
	DvarValue current;
	DvarValue latched;
	DvarValue reset;
	DvarLimits domain;
	dvar_s* hashNext;

	const char *description;
};
static_assert(offsetof(dvar_s, current) == 0x10 && offsetof(dvar_s, domain) == 0x40, "dvar_s layout");
static_assert(offsetof(dvar_s, hashNext) == 0x50, "dvar_s layout");

using dvar_t = dvar_s;

enum csParseFieldType_t : __int32
{
    CSPFT_STRING = 0x0,
    CSPFT_STRING_MAX_STRING_CHARS = 0x1,
    CSPFT_STRING_MAX_QPATH = 0x2,
    CSPFT_STRING_MAX_OSPATH = 0x3,
    CSPFT_INT = 0x4,
    CSPFT_QBOOLEAN = 0x5,
    CSPFT_BOOL = 0x6,
    CSPFT_FLOAT = 0x7,
    CSPFT_MPH_TO_INCHES_PER_SEC = 0x8,
    CSPFT_MILLISECONDS = 0x9,
    CSPFT_FX = 0xA,
    CSPFT_XMODEL = 0xB,
    CSPFT_MATERIAL = 0xC,
    CSPFT_UNKNOWN_13 = 0xD,
    CSPFT_SOUND = 0xE,
    CSPFT_TRACER = 0xF,
    CSPFT_NUM_BASE_FIELD_TYPES = 0x10,
};

enum weapFieldType_t : __int32
{
    WFT_WEAPONTYPE = CSPFT_NUM_BASE_FIELD_TYPES,
    WFT_WEAPONCLASS,
    WFT_OVERLAYRETICLE,
    WFT_PENETRATE_TYPE,
    WFT_IMPACT_TYPE,
    WFT_STANCE,
    WFT_PROJ_EXPLOSION,
    WFT_OFFHAND_CLASS,
    WFT_ANIMTYPE,
    WFT_ACTIVE_RETICLE_TYPE,
    WFT_GUIDED_MISSILE_TYPE,
    WFT_BOUNCE_SOUND,
    WFT_STICKINESS,
    WFT_OVERLAYINTERFACE,
    WFT_INVENTORYTYPE,
    WFT_FIRETYPE,
    WFT_AMMOCOUNTER_CLIPTYPE,
    WFT_ICONRATIO_HUD,
    WFT_ICONRATIO_AMMOCOUNTER,
    WFT_ICONRATIO_KILL,
    WFT_ICONRATIO_DPAD,
    WFT_HIDETAGS,
    WFT_NOTETRACKSOUNDMAP,
    WFT_NUM_FIELD_TYPES,
};

struct cspField_t
{
	const char *szName;
	intptr_t iOffset;
	int iFieldType;
};
static_assert(sizeof(cspField_t) == 0x18);
static_assert(offsetof(cspField_t, iFieldType) == 0x10);

union FloatWriteSwap_union
{
	float f;
	int n;
	uint8_t b[4];
};

union FloatReadSwap_union
{
	float f;
	int n;
	uint8_t b[4];
};

inline bool I_IsColorString(const char *str)
{
    return str[0] == '^' && (str[1] >= '0' && str[1] <= '9' || str[1] == 'a');
}
const char *__cdecl Com_GetFilenameSubString(const char *pathname);

void __cdecl Com_DefaultExtension(char *path, uint32_t maxSize, const char *extension);

__int16 __cdecl ShortNoSwap(__int16 l);
int __cdecl LongSwap(int l);
unsigned __int64 __cdecl Long64Swap(unsigned __int64 l);
__declspec(noinline) unsigned __int64 __cdecl Long64NoSwap(unsigned __int64 ll);
float __cdecl FloatReadSwap(int n);
float __cdecl FloatReadNoSwap(int n);
int __cdecl FloatWriteSwap(float f);
int __cdecl FloatWriteNoSwap(float f);
void __cdecl Swap_Init();

int Com_sprintf(char *dest, int size, const char *fmt, ...);

bool __cdecl CanKeepStringPointer(const char *string);
void __cdecl Com_InitThreadData(int threadContext);
void Com_InitOwnThreadData();

inline uint32_t __cdecl LongNoSwap(uint32_t color);

#define arr_esize(a) (sizeof((a)[0]))
#define arr_cnt(a) (sizeof(a)/arr_esize(a))
#define ARRAY_COUNT(a) ((int)arr_cnt(a))
struct va_info_t
{
	char va_string[2][1024];
	int index;
};

struct TraceCheckCount
{
	int global;
	int *partitions;
};
struct TraceThreadInfo
{
	TraceCheckCount checkcount;
};

enum TraceHitType : __int32
{
	TRACE_HITTYPE_NONE = 0x0,
	TRACE_HITTYPE_ENTITY = 0x1,
	TRACE_HITTYPE_DYNENT_MODEL = 0x2,
	TRACE_HITTYPE_DYNENT_BRUSH = 0x3,
	TRACE_HITTYPE_GLASS = 0x4,
};

struct trace_t
{

	trace_t()
	{
		memset(this, 0, sizeof(trace_t));
	}
	float fraction;
	float normal[3];
	int surfaceFlags;
	int contents;
	const char *material;
	TraceHitType hitType;
	uint16_t hitId;
	uint16_t modelIndex;
	uint16_t partName;
	uint16_t partGroup;
	bool allsolid;
	bool startsolid;
	bool walkable;

};

int __cdecl Sys_Milliseconds();

char __cdecl Com_Filter(const char *filter, char *name, int casesensitive);
char __cdecl Com_FilterPath(const char *filter, const char *name, int casesensitive);
int __cdecl Com_HashKey(const char *string, int maxlen);

inline bool __cdecl Com_BitCheckAssert(const uint32_t *array, int bitNum, int size)
{
	iassert(array);
	iassert(bitNum < (8 * size));

	return (array[bitNum >> 5] & (1 << (bitNum & 31))) != 0;
}

inline void __cdecl Com_BitClearAssert(uint32_t *array, int bitNum, int size)
{
	iassert(array);
	iassert(bitNum < (8 * size));

	array[bitNum >> 5] &= ~(1 << (bitNum & 31));
}

inline int CountLeadingZeros(uint32_t value)
{

    int zeros = (value & 0xFFFF0000) == 0 ? 16 : 0;
    value <<= zeros;
    int shift = (value & 0xFF000000) == 0 ? 8 : 0;
    value <<= shift;
    zeros += shift;
    shift = (value & 0xF0000000) == 0 ? 4 : 0;
    value <<= shift;
    zeros += shift;
    shift = (value & 0xC0000000) == 0 ? 2 : 0;
    value <<= shift;
    zeros += shift;
    shift = ~(value >> 31) & 1;
    value <<= shift;
    zeros += shift;
    return zeros + (~(value >> 31) & 1);
}

inline void __cdecl Com_BitSetAssert(uint32_t *array, int bitNum, int size)
{
	iassert(array);
	iassert(bitNum < (8 * size));

	array[bitNum >> 5] |= 1 << (bitNum & 31);
}

enum trType_t : __int32
{
	TR_STATIONARY = 0x0,
	TR_INTERPOLATE = 0x1,
	TR_LINEAR = 0x2,
	TR_LINEAR_STOP = 0x3,
	TR_SINE = 0x4,
	TR_GRAVITY = 0x5,
	TR_LOW_GRAVITY = 0x6,
	TR_ACCELERATE = 0x7,
	TR_DECELERATE = 0x8,
	TR_PHYSICS = 0x9,
	TR_FIRST_RAGDOLL = 0xA,
	TR_RAGDOLL = 0xA,
	TR_RAGDOLL_GRAVITY = 0xB,
	TR_CONVEYOR = 0xC,
	TR_LAST_RAGDOLL = 0xC,
};

struct StringTableCell
{
	const char *string;
	int hash;
};
static_assert(sizeof(StringTableCell) == 0x10);

struct StringTable
{
	const char *name;
	int columnCount;
	int rowCount;
	StringTableCell *values;
};
static_assert(sizeof(StringTable) == 0x18);

union XAssetHeader;

template <typename T, typename U>
inline constexpr T truncate_cast(U value)
{

	iassert(value == (T)value);

	return static_cast<T>(value);
}

#define CONTENTS_SOLID               0x00000001
#define CONTENTS_FOLIAGE             0x00000002
#define CONTENTS_NONCOLLIDING        0x00000004
#define CONTENTS_AI_AVOID            CONTENTS_NONCOLLIDING
#define CONTENTS_VEHICLETRIGGER      0x00000008
#define CONTENTS_GLASS               0x00000010
#define CONTENTS_WATER               0x00000020
#define CONTENTS_CANSHOOTCLIP        0x00000040
#define CONTENTS_MISSILECLIP         0x00000080
#define CONTENTS_ITEM                0x00000100
#define CONTENTS_VEHICLECLIP         0x00000200
#define CONTENTS_ITEMCLIP            0x00000400
#define CONTENTS_SKY                 0x00000800
#define CONTENTS_AI_NOSIGHT          0x00001000
#define CONTENTS_CLIPSHOT            0x00002000
#define CONTENTS_ACTOR               0x00004000
#define CONTENTS_FAKE_ACTOR          0x00008000
#define CONTENTS_PLAYERCLIP          0x00010000
#define CONTENTS_MONSTERCLIP         0x00020000
#define CONTENTS_AXISTRIGGER         0x00040000
#define CONTENTS_ALLIESTRIGGER       0x00080000
#define CONTENTS_NEUTRALTRIGGER      0x00100000
#define CONTENTS_USE                 0x00200000
#define CONTENTS_NONSENTIENTTRIGGER  0x00400000
#define CONTENTS_VEHICLE             0x00800000
#define CONTENTS_MANTLE              0x01000000
#define CONTENTS_PLAYER              0x02000000
#define CONTENTS_CORPSE              0x04000000
#define CONTENTS_DETAIL              0x08000000
#define CONTENTS_STRUCTURAL          0x10000000
#define CONTENTS_TRANSLUCENT         0x20000000
#define CONTENTS_LOOKAT              CONTENTS_TRANSLUCENT
#define CONTENTS_PLAYERTRIGGER       0x40000000
#define CONTENTS_NODROP              0x80000000

#define CONTENTS_ANY_TRIGGER (CONTENTS_VEHICLETRIGGER | CONTENTS_AXISTRIGGER | CONTENTS_ALLIESTRIGGER | CONTENTS_NEUTRALTRIGGER | CONTENTS_NONSENTIENTTRIGGER | CONTENTS_PLAYERTRIGGER)

#define MASK_ALL         (-1)
#define MASK_SOLID       CONTENTS_SOLID
#define MASK_WATER       CONTENTS_WATER
#define MASK_WEAPONCLIP  (CONTENTS_MISSILECLIP | CONTENTS_CLIPSHOT)
#define MASK_PLAYERSOLID (CONTENTS_SOLID | CONTENTS_GLASS | CONTENTS_ACTOR | CONTENTS_PLAYERCLIP | CONTENTS_VEHICLE | CONTENTS_PLAYER)
#define MASK_SHOT        (CONTENTS_SOLID | CONTENTS_GLASS | CONTENTS_WATER | CONTENTS_SKY | CONTENTS_CLIPSHOT | CONTENTS_ACTOR | CONTENTS_FAKE_ACTOR | CONTENTS_VEHICLE | CONTENTS_PLAYER)

#define MASK_AIMTARGET_VISIBILITY (CONTENTS_SOLID | CONTENTS_FOLIAGE | CONTENTS_AI_NOSIGHT | CONTENTS_CLIPSHOT | CONTENTS_VEHICLE)
#define MASK_PLAYER_VISIBILITY (CONTENTS_SOLID | CONTENTS_AI_NOSIGHT | CONTENTS_CLIPSHOT | CONTENTS_VEHICLE | CONTENTS_PLAYER)
#define MASK_ADS_DOF_TRACE (CONTENTS_SOLID | CONTENTS_GLASS | CONTENTS_WATER | CONTENTS_ITEMCLIP | CONTENTS_SKY | CONTENTS_CLIPSHOT | CONTENTS_ACTOR | CONTENTS_VEHICLE)
#define MASK_HELI_DUST_TRACE (CONTENTS_SOLID | CONTENTS_GLASS | CONTENTS_WATER | CONTENTS_SKY)

#define MASK_CHARACTER (CONTENTS_PLAYER | CONTENTS_ACTOR)

#define MASK_IGNORE_CHARACTERS (~MASK_CHARACTER)

#define MASK_DEADSOLID (MASK_PLAYERSOLID & ~MASK_CHARACTER)

static_assert(MASK_PLAYERSOLID == 0x02814011);
static_assert(MASK_DEADSOLID == 0x00810011);
static_assert(MASK_SHOT == 0x0280E831);
static_assert(MASK_WEAPONCLIP == 0x00002080, "MASK_WEAPONCLIP must match the IW3 weapon clip mask");
static_assert(MASK_PLAYER_VISIBILITY == 0x02803001, "MASK_PLAYER_VISIBILITY must match the IW3 player visibility mask");
static_assert(CONTENTS_ANY_TRIGGER == 0x405C0008, "CONTENTS_ANY_TRIGGER must include every IW3 trigger type");

extern unsigned __int64(__cdecl *_LittleLong64)(unsigned __int64);

__declspec(noinline) uint32_t __cdecl LongNoSwap(uint32_t color)
{
    return color;
}

__declspec(noinline) __int16 __cdecl ShortSwap(__int16 l)
{
    uint8_t b1, b2;

    b1 = l & 255;
    b2 = (l >> 8) & 255;

    return (b1 << 8) + b2;
}

