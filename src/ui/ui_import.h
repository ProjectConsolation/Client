#pragma once

// Everything the menus need from the rest of the engine. The menus call nothing else, so that they can run
// alone (menu_check.cpp) and be connected one system at a time. UI_SetImports refuses a table with holes.
// Addresses are those of the DLL functions that stand behind an import.

#include "database/zone/load_menu.h"
#include "database/zone/load_render.h"
#include "database/zone/zone_registry.h"

#include <cstddef>
#include <cstdint>

namespace qos
{

struct ScreenPlacement;

enum UiErrorCode : int32_t
{
    UI_ERR_FATAL = 0,
    UI_ERR_DROP = 1,
    UI_ERR_LOCALIZATION = 6,
};

// The channels of Com_Printf that the menus use.
enum UiPrintChannel : int32_t
{
    UI_CHANNEL_UI = 13,
    UI_CHANNEL_CLIENT = 14,
    UI_CHANNEL_SYSTEM = 16,
};

enum UiDvarType : int32_t
{
    UI_DVAR_BOOL = 0,
    UI_DVAR_FLOAT = 1,
    UI_DVAR_VEC2 = 2,
    UI_DVAR_VEC3 = 3,
    UI_DVAR_VEC4 = 4,
    UI_DVAR_INT = 5,
    UI_DVAR_ENUM = 6,
    UI_DVAR_STRING = 7,
    UI_DVAR_COLOR = 8,
};

struct UiDvarDef
{
    const char *name;
    UiDvarType type;
    const char *defaultValue;
    const char *minimum; // null: no limit
    const char *maximum;
    uint16_t flags;      // as in docs/DVARS.md
    uint16_t flagsPC;    // the second flag word of the PC version
    const char *description;
};

struct UiSystemImports
{
    void (*print)(int32_t channel, const char *text);
    void (*printWarning)(int32_t channel, const char *text);
    void (*printError)(const char *text);
    void (*error)(int32_t code, const char *text); // Com_Error, does not return
    int32_t (*milliseconds)();                     // since the start of the program
    // Com_Error of the text gives it a leading 0x15 / 0x14, these stay in the texts.
    const char *(*localize)(const char *reference); // SEH_StringEd_GetString: null when there is no such text
    void (*addCommand)(int32_t localClientNum, const char *text);     // Cbuf_AddText
    void (*insertCommand)(int32_t localClientNum, const char *text);  // Cbuf_InsertText
    void (*executeNow)(int32_t localClientNum, int32_t controllerIndex, const char *text); // Cbuf_ExecuteBuffer
    int32_t (*commandArgCount)();
    const char *(*commandArg)(int32_t index);
    // Player profiles
    int32_t (*listProfiles)(const char **names, int32_t maxCount); // folders below players, the text stays valid
    bool (*createProfile)(const char *name);  // Com_NewPlayerProfile
    bool (*deleteProfile)(const char *name);  // 0x103F1960
    void (*loadProfile)(int32_t localClientNum, const char *name); // 0x103F1C00
    int32_t (*installedLanguage)(int32_t language); // 0x103C9720: this one or the next that is installed
    int32_t (*decimalSeparator)();            // 0x103F5B90: '.' or ',' by language
};

struct UiDvarImports
{
    void (*registerDvar)(const UiDvarDef &def); // an existing dvar keeps its value
    bool (*exists)(const char *name);
    UiDvarType (*type)(const char *name);
    const char *(*getString)(const char *name); // Dvar_GetVariantString: "" for an unknown dvar
    double (*getNumber)(const char *name);     // Dvar_GetInt, Dvar_GetFloat: 0 for an unknown dvar
    // Dvar_SetFromStringFromSource, or a new dvar "External Dvar" with the flag EXTERNAL.
    void (*set)(const char *name, const char *value);
    int32_t (*enumCount)(const char *name); // 0 for a dvar that is no enum
    const char *(*enumString)(const char *name, int32_t index);
};

struct UiKeyImports
{
    int32_t (*getCatchers)();
    void (*setCatchers)(int32_t catchers);
    void (*clearStates)(int32_t localClientNum);          // CL_ClearKeys, 0x1031AB90
    void (*allowQuickMessageInput)(bool allow);           // byte_11A7AB88
    bool (*getOverstrikeMode)(int32_t localClientNum);
    void (*setOverstrikeMode)(int32_t localClientNum, bool overstrike);
    const char *(*getBinding)(int32_t localClientNum, int32_t key); // null when nothing is bound
    void (*setBinding)(int32_t localClientNum, int32_t key, const char *binding);
    // SUQOS: DEVIATION - for a gamepad. The keys that are shown, and what does the action on them.
    bool (*showsKey)(int32_t key);
    const char *(*commandForDevice)(const char *command);
    const char *(*keyName)(int32_t key);                  // 0x102FFFE0, the name or its text reference
    void (*setMousePosition)(int32_t x, int32_t y);       // in the window
    void (*showCursor)(bool show);                        // the cursor of Windows, 0x102C3450
};

struct UiSoundImports
{
    void (*playByName)(int32_t localClientNum, const char *alias);
    void (*stopBus)(const char *bus); // 0x103FCA30
    void (*fadeAll)(float volume, int32_t milliseconds);
};

// The parameters are those of R_AddCmdDrawStretchPic, R_AddCmdDrawQuadPic and R_AddCmdDrawText. There is no clip
// command: the DLL cuts texts by character counts and pictures by texture coordinates.
struct UiRenderImports
{
    void (*drawStretchPic)(float x, float y, float w, float h, float s0, float t0, float s1, float t1,
        const float *color, Material *material, int32_t flags);
    void (*drawQuadPic)(const float (*verts)[2], const float *color, Material *material); // 4 corners
    // style: 0 plain, 3 shadow, 6 more shadow, 128 (see UiTextStyle)
    void (*drawText)(const char *text, int32_t maxChars, Font_s *font, float x, float y, float xScale, float yScale,
        float rotation, const float *color, int32_t style);
    void (*drawTextWithCursor)(const char *text, int32_t maxChars, Font_s *font, float x, float y, float xScale,
        float yScale, float rotation, const float *color, int32_t style, int32_t cursorPos, int32_t cursorChar);
    int32_t (*textWidth)(const char *text, int32_t maxChars, Font_s *font); // R_TextWidth
    // R_TextLineWrapPosition (0x1037CE60): where the next line starts
    const char *(*textLineWrap)(const char *text, int32_t bufferSize, int32_t pixelsAvailable, Font_s *font,
        float scale);
    Material *(*registerMaterial)(const char *name); // the default material for ""
    Font_s *(*registerFont)(const char *name);
    float (*loadedFraction)(); // DB_GetLoadedFraction
    void (*displaySize)(int32_t *width, int32_t *height, float *aspect);
};

// The Scaleform movies, see docs/SCALEFORM.md. A movie is an opaque pointer.
struct UiMovieImports
{
    void *(*find)(const char *name); // 0x1040CB60: null when it is not loaded
    void (*getSize)(void *movie, int32_t *width, int32_t *height);
    void (*draw)(void *movie, float x, float y, float w, float h); // R_AddCmdDrawMovie, 0x103BF670
    void (*advance)(int32_t time, void *movie);                    // 0x1040C470, main thread
    bool (*keyEvent)(void *movie, int32_t key, bool down);         // 0x1040BA60, true when the movie used it
    bool (*mouseMove)(void *movie, float x, float y);              // 0x1040B980
    // The ActionScript functions as.shared.GlobalFunctions.*
    void (*beginFeederData)(void *movie, float feeder, int32_t count);
    void (*addFeederItem)(void *movie, float feeder, const char *text, bool wide);
    void (*endFeederData)(void *movie, float feeder);
    void (*start)(int32_t localClientNum);       // 0x1040D5D0 and 0x1040CCE0, when the menus are loaded
    void (*stop)();                              // 0x1040CE00
    // 0x1040E7F0: restarts all movies and tells them which screen to show, with a message box when there is a
    // text. title and text can be null.
    void (*gotoScreen)(const char *screen, const char *title, const char *text);
    void (*reconnecting)();                      // 0x1040DCF0
    void (*gettingDataClosed)();                 // byte_106CBCC4
};

// The state of the client and the client game that expressions and owner draws show.
struct UiClientImports
{
    int32_t (*controllerIndex)(int32_t localClientNum); // 0x1031CAA0
    int32_t (*connectionState)();                       // clientUIActives.connectionState, 10 = in the game
    const char *(*configString)(int32_t index);
    const char *(*scriptMainMenu)();                    // byte_12A56ED9: what Escape opens in the game
    bool (*isIngame)();                                 // byte_11A7AB89: the client game runs
    bool (*uiActiveOverride)();                         // byte_12A89993
    int32_t (*getStat)(int32_t controllerIndex, int32_t stat); // 0x102403D0
    void (*setStat)(int32_t controllerIndex, int32_t stat, int32_t value);
    bool (*isFlashbanged)();                            // 0x10293D00
    bool (*isScoped)(int32_t localClientNum);           // 0x10295490
    bool (*isInKillcam)();
    bool (*isSelectingLocation)();
    bool (*isDead)(int32_t localClientNum);             // 0x102B0F60
    bool (*nightvision)(int32_t localClientNum);        // 0x1028E240
    int32_t (*clipAmmo)(int32_t localClientNum);        // 0x102B0F40
    bool (*aimsJavelin)(int32_t localClientNum);        // 0x102C9B50
    int32_t (*team)(int32_t localClientNum);            // of the followed player in the last snapshot, 0 without one
    const char *(*teamName)(int32_t localClientNum);      // 0x102B19C0
    const char *(*otherTeamName)(int32_t localClientNum); // 0x102B1920
    int32_t (*teamScore)(int32_t team);
    bool (*isWritingSave)();                            // 0x102C9C60
    void (*makeLoadout)(char *text, int32_t size);      // 0x10293810: slot name in, "class/default_mp/..." out
    void (*drawGameMessageWindow)(int32_t localClientNum, int32_t window, int32_t x, int32_t y, int32_t horzAlign,
        int32_t vertAlign, Font_s *font, float textScale, const float *color, int32_t textStyle,
        int32_t textAlignMode, int32_t mode);           // 0x103181F0
    // CG_OwnerDraw (0x102AC4E0). Only called in the game.
    void (*ownerDraw)(int32_t localClientNum, const rectDef_s &rect, float textX, float textY, int32_t ownerDraw,
        int32_t align, Font_s *font, float textScale, const float *color, Material *material, int32_t textStyle,
        int32_t textAlignMode, const rectDef_s &parentRect);
    // The state of a running connection, for the connect screen.
    void (*connectionInfo)(int32_t *state, int32_t *connectPacketCount, const char **serverName,
        const char **message);
    bool (*isServerListPlayer)(int32_t clientNum, char *name, int32_t size); // 0x102FFEC0
    int32_t (*maxClients)();                            // sv_maxclients in the server info
};

struct UiServerInfo
{
    char address[192]; // what the command connect wants: address, key and id of the session, slots, nonce
    char hostName[32];
    char mapName[32];
    char game[24];
    char gameType[16];
    int32_t clients;
    int32_t maxClients;
    int32_t ping;
    int32_t minPing;
    int32_t maxPing;
};

// The list of local servers (128 of 208 bytes at 0x11255DA8). The internet and favourite sources are empty.
struct UiServerListImports
{
    int32_t (*count)();
    const UiServerInfo *(*get)(int32_t index); // null out of range
    bool (*isVisible)(int32_t index);
    void (*setVisible)(int32_t index, bool visible);
    void (*resetPings)();          // all to -1
};

struct UiPartyImports
{
    bool (*inLobby)();             // dword_111F3B4C
    bool (*inPrivateParty)();      // dword_111D10BC
    bool (*isPrivatePartyHost)();  // dword_111D10B4
    bool (*isPrivatePartyHostInLobby)(); // 0x102C9D70
    int32_t (*privatePartyMembers)();    // 0 without a party
    bool (*isPrivateMatch)();      // xblive_privatematch
    bool (*isStartingOnline)();    // byte_1157C0A1, or a waiting invite (the check at the start of 0x102CC800)
    // The party calls of UI_SetActiveMenu for the screens 8, 10, 11 and 12 (Party_Sleep 0x10327130,
    // Party_StopParty, Party_Awake 0x103252E0).
    void (*enterScreen)(int32_t controllerIndex, int32_t screen);
    void (*selectMember)(int32_t localClientNum, int32_t index, bool party); // the player of the next commands
    void (*toggleMute)(int32_t localClientNum);      // of the selected player
    void (*showGamerCard)(int32_t localClientNum);   // of the selected player
    bool (*canKick)();                               // the selected player is a member and we are the host
    void (*kick)();                                  // PartyHost_RemovePlayer "@PLATFORM_KICKEDFROMPARTY"
    const char *(*selectedName)();
    // Feeders and owner draws whose data belongs to the party, playlist, leaderboard and unlock code.
    int32_t (*feederCount)(int32_t localClientNum, int32_t feeder);
    const char *(*feederText)(int32_t localClientNum, itemDef_s *item, int32_t feeder, int32_t index, int32_t column,
        Material **handle);
    void (*feederSelection)(int32_t localClientNum, int32_t feeder, int32_t index);
    bool (*feederIsSelf)(int32_t localClientNum, int32_t feeder, int32_t index); // drawn in ui_playerPartyColor
    // "m" muted, "n" cannot talk, "t" talking, "s" silent; null for no entry
    const char *(*feederTalkState)(int32_t localClientNum, int32_t feeder, int32_t index);
    int32_t (*leaderboardType)();                    // dword_116101CC, 0 to 3
    bool (*canUsePlaylist)(int32_t localClientNum, bool forSelection); // 0x102D9770, 0x102D9800
    bool (*clampCursor)(int32_t localClientNum, itemDef_s *item);      // 0x102DEE10 for its own feeders
    void (*ownerDraw)(int32_t localClientNum, int32_t ownerDraw, const rectDef_s &rect, Font_s *font,
        float textScale, const float *color, int32_t textStyle, int32_t textAlignMode); // 266 to 276 but 273
    void (*refreshLeaderboards)();
    void (*viewGamerCard)();       // 0x1023F380
    int32_t (*maxPlayers)();       // dword_112EBEF8, for owner draw 273
    // The game types that a playlist file brings (dword_1055AF00 + 1 at 0x113C6F98). With any, they replace the
    // game types of the game in feeder 29.
    int32_t (*playlistGameTypeCount)();
    void (*playlistGameType)(int32_t index, const char **name, const char **displayName);
};

struct UiImports
{
    UiSystemImports sys;
    UiDvarImports dvar;
    UiKeyImports key;
    UiSoundImports sound;
    UiRenderImports render;
    UiMovieImports movie;
    UiClientImports client;
    UiServerListImports servers;
    UiPartyImports party;
};
static_assert(sizeof(UiImports) % sizeof(void *) == 0);

extern UiImports uii;

// Copies the table. Stops with an error when a function is missing: an import has no silent default.
bool UI_SetImports(const UiImports &imports);

} // namespace qos
