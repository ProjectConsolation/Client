#pragma once

// The Scaleform movies of the menus, docs/SCALEFORM.md.
//
// To connect them:
//   SF_SetHost(host);
//   SF_FillGfxHost(&gfxHost);         before R_SetHost
//   SF_FillMovieImports(&ui.movie);   before UI_SetImports
// ui_mp has to be loaded before UI_Init: the glyphs of the fonts are in it.

#include "sf_host.h"

#include <string>

namespace qos
{

struct GfxHost;

bool SF_SetHost(const SfHost &host);
void SF_FillGfxHost(GfxHost *host);
void SF_FillMovieImports(UiMovieImports *movie);

// ---- what the menus use through UiMovieImports ----

struct SfPlayStream;

bool SF_Init(int32_t localClientNum);     // 0x1040D5D0
void SF_Shutdown();                       // 0x1040CE00
SfPlayStream *SF_GetMovie(const char *name); // 0x1040CB60: the file without folder and extension
void SF_GetMovieSize(const SfPlayStream *stream, int32_t *width, int32_t *height);
// time: milliseconds, or -1 for now. Does nothing on another thread than the one of SF_Init.
void SF_AdvancePlayStream(int32_t time, SfPlayStream *stream); // 0x1040C470
void SF_DrawPlayStream(SfPlayStream *stream, float x, float y, float w, float h); // 0x103BF670
void SF_PlayStreamHandleKey(SfPlayStream *stream, int32_t key, bool down); // 0x1040BA60
void SF_PlayStreamMouseMove(SfPlayStream *stream, float x, float y);       // 0x1040B980, of 640 x 480
void SF_ResumeMovieNum(int32_t index);    // 0x1040CCE0
void SF_PauseAllMovies();                 // 0x1040CD50
void SF_ResumeAllMovies();                // 0x1040CEB0
// Goes to a screen, with a message box when there is a text. title and text can be null.
void SF_SwitchToScreen(const char *screen, const char *title, const char *text); // 0x1040E7F0

// ---- news for the movies, shown when they run next ----

void SF_OnSignInChanged();                   // 0x1040DDA0
void SF_ShowReconnecting();                  // 0x1040DCF0
void SF_HideWorkingDialog();                 // 0x1040DCE0
void SF_AnswerScreen(bool success);          // 0x1040DCD0: for a screen that waits, with the text of the last message
void SF_ClearAnswerScreen();                 // 0x1040DD90
void SF_OnDvarChanged();                     // 0x1040DCC0: the fields are read again 3 frames later
void SF_OnSystemUiClosed(int32_t result);    // 0x1040DCB0
void SF_ForceShutdownIngameMenu();           // 0x1040DDB0
void SF_StartPhone();                        // 0x1040DD70

} // namespace qos
