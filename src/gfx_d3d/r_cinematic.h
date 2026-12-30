#pragma once

// The Bink videos: the full-screen cinematic (R_Cinematic_*) and the videos inside Scaleform movies (R_MovieVideo_*).
//
// The files are Bink 1 (BIKi). bink2w64.dll plays them; it has to lie beside the exe. Without it every video is
// black and ends at once, after one warning.
//
// Functions with R_ are for the main thread, those with RB_ for the thread that draws.

#include "r_d3d.h"

namespace qos
{

struct CinematicHost
{
    const char *(*gameFolder)() = nullptr;     // without a trailing slash
    const char *(*languageFolder)() = nullptr; // "english"
    int32_t (*languageIndex)() = nullptr;      // the GameLanguage registry value: which sound tracks play
    float (*volume)() = nullptr;               // 0 to 1
    int32_t (*speakerCount)() = nullptr;       // dword_106EDDF8
    // The full path of bink2w64.dll. Null: beside the exe.
    const char *(*binkLibrary)() = nullptr;
    // SUQOS: DEVIATION - of the Client mod: the background of the menus is wine red. Null: never.
    bool (*tintsMenuVideo)() = nullptr;
};
void R_Cinematic_SetHost(const CinematicHost &host);

enum CinematicPlaybackFlags : uint32_t
{
    CINEMATIC_LOOPING = 0x2,
    CINEMATIC_HIGH_PRIORITY = 0x4, // of the DLL's own thread, has no effect here
    CINEMATIC_MEMORY_RESIDENT = 0x8,
    CINEMATIC_FROM_RAWFILE = 0x20, // video/<name>.bik in the loaded zones
    // stream_video sets 0x100 as well; nothing in the DLL tests it.
};

// Asks for a cinematic; it starts when the screen it belongs to is drawn next.
void R_Cinematic_StartPlayback(const char *name, uint32_t playbackFlags);    // 0x103BA640
void R_Cinematic_StartPlaybackNow(const char *name, uint32_t playbackFlags); // 0x103BAA90
void R_Cinematic_StopPlayback();                                             // 0x103BACB0
void R_Cinematic_SetPaused(bool paused);
bool R_Cinematic_IsNextReady();
void R_Cinematic_StartNextPlayback(); // 0x103BAA30
bool R_Cinematic_IsFinished();
bool R_Cinematic_IsInProgress();
// SUQOS: DEVIATION - the movie of the menu stops its video when it goes to its loading screen. A match that starts from the
// console or by a command does not go there: the video rests until there is no game any more.
void R_Cinematic_SuspendMenuVideo();
void R_Cinematic_ResumeMenuVideo();
// The whole window, with black bars above and below when it is narrower than 16:9.
void R_Cinematic_DrawFullScreen(); // 0x103BC130
// While in the game: starts what was asked for, stops what has ended and draws 854 x 480 virtual pixels in the
// middle of the 640 x 480 ones. left is ScreenPlacement::subScreenLeft + virtualLeft. False when nothing plays.
// jb_mp_s: 0x102DBB90, 0x103BC2E0
bool R_Cinematic_DrawInGame(float scaleX, float scaleY, float left);
// Around a restart of the renderer: the cinematic goes on from the last key frame. The render thread must be stopped.
void R_Cinematic_Shutdown(); // 0x103BB920
void R_Cinematic_Init();     // 0x103BC6C0

// Decodes the next picture when it is due and binds it to the code images of the material "cinematic". At the start
// of each frame. jb_mp_s: 0x103BB210
void RB_Cinematic_UpdateFrame();

// The textures of all videos, around a reset of the device.
void R_Cinematic_ReleaseDeviceObjects(); // 0x103BB440
void R_Cinematic_CreateDeviceObjects();  // 0x103BC600

// ---- videos inside movies ----

constexpr int32_t MOVIE_VIDEO_NONE = -1;

bool R_MovieVideo_Open(const char *name);                // 0x104120A0
void R_MovieVideo_CloseAll();                            // 0x10411F50. The render thread must be stopped
int32_t R_MovieVideo_Find(const char *name);             // 0x10411D90, ignores case
bool R_MovieVideo_Pause(const char *name, bool paused);  // false when there is no such video
bool R_MovieVideo_SetLooping(const char *name, bool looping);
bool R_MovieVideo_Restart(const char *name);
// Y, Cr, Cb and alpha (null without one). False when there is no picture.
bool RB_MovieVideo_GetPlanes(int32_t video, IDirect3DTexture9 *planes[4]); // 0x10412460

} // namespace qos
