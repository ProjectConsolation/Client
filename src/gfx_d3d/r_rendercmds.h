#pragma once

// The front end: a frame is a list of commands that the back end draws, on its own thread when it can.
//
//   R_BeginFrame, R_AddCmd..., R_EndFrame
//
// A command starts with its number and size. Numbers and the meaning of the fields are those of the DLL
// (table of functions: 0x104BC700); the structs are wider where they hold pointers.

#include "r_state.h"

#include <cstdint>

namespace qos
{

enum GfxRenderCommand : uint16_t
{
    RC_END_OF_LIST = 0,
    RC_SET_MATERIAL_COLOR = 1,
    RC_SAVE_SCREEN = 2,
    RC_SAVE_SCREEN_SECTION = 3,
    RC_CLEAR_SCREEN = 4,
    RC_SET_VIEWPORT = 5,
    RC_STRETCH_PIC = 6,
    RC_STRETCH_PIC_FLIP_ST = 7,
    RC_STRETCH_PIC_ROTATE_XY = 8,
    RC_STRETCH_PIC_ROTATE_ST = 9,
    RC_STRETCH_RAW = 10,
    RC_DRAW_QUAD_PIC = 11,
    RC_DRAW_FULL_SCREEN_COLORED_QUAD = 12,
    RC_DRAW_TEXT_2D = 13,
    RC_DRAW_TEXT_3D = 14,
    RC_BLEND_SAVED_SCREEN_BLURRED = 15,
    RC_BLEND_SAVED_SCREEN_FLASHED = 16,
    RC_DRAW_POINTS = 17,
    RC_DRAW_LINES = 18,
    RC_DRAW_TRIANGLES = 19,
    RC_PROJECTION_SET = 20,
    RC_DRAW_SCALEFORM = 21,
    RC_COUNT = 22,

    // Commands with this bit are for another pass over the list (0x103B4B30).
    RC_LAYER_BIT = 0x8000,
};

struct GfxCmdHeader
{
    uint16_t id;
    uint16_t byteCount;
};

struct GfxCmdSetMaterialColor
{
    GfxCmdHeader header;
    float color[4];
};

struct GfxCmdSaveScreen
{
    GfxCmdHeader header;
    int32_t screenTimerId;
};

struct GfxCmdSaveScreenSection
{
    GfxCmdHeader header;
    float s0, t0, ds, dt;
    int32_t screenTimerId;
};

struct GfxCmdClearScreen
{
    GfxCmdHeader header;
    uint8_t whichToClear; // D3DCLEAR_*
    uint8_t stencil;
    float depth;
    float color[4];
};

struct GfxCmdSetViewport
{
    GfxCmdHeader header;
    GfxViewport viewport;
};

struct GfxCmdStretchPic // also for RC_STRETCH_PIC_FLIP_ST
{
    GfxCmdHeader header;
    const Material *material;
    float x, y, w, h;
    float s0, t0, s1, t1;
    uint32_t color;
};

struct GfxCmdStretchPicRotateXY
{
    GfxCmdHeader header;
    const Material *material;
    float x, y, w, h;
    float s0, t0, s1, t1;
    uint32_t color;
    float rotation; // degrees
};

struct GfxCmdStretchPicRotateST
{
    GfxCmdHeader header;
    const Material *material;
    float x, y, w, h;
    float centerS, centerT;
    float radiusST;
    float scaleFinalS, scaleFinalT;
    uint32_t color;
    float rotation; // degrees
};

struct GfxCmdStretchRaw
{
    GfxCmdHeader header;
    int32_t x, y, w, h;
    int32_t cols, rows;
    const uint8_t *data; // R, G, B, A
};

struct GfxCmdDrawQuadPic
{
    GfxCmdHeader header;
    const Material *material;
    float verts[4][2];
    uint32_t color;
};

struct GfxCmdDrawFullScreenColoredQuad
{
    GfxCmdHeader header;
    const Material *material;
    float s0, t0, s1, t1;
    uint32_t color;
};

enum GfxTextRenderFlags : uint32_t
{
    TEXT_RENDERFLAG_FORCEMONOSPACE = 0x01,
    TEXT_RENDERFLAG_CURSOR = 0x02,
    TEXT_RENDERFLAG_DROPSHADOW = 0x04,
    TEXT_RENDERFLAG_DROPSHADOW_EXTRA = 0x08, // set by style 6, but the back end tests 0x20 instead
    TEXT_RENDERFLAG_GLOW = 0x10,
    TEXT_RENDERFLAG_GLOW_FORCE_COLOR = 0x20,
    TEXT_RENDERFLAG_FX_DECODE = 0x40,
    TEXT_RENDERFLAG_PADDING = 0x80,
};

struct GfxCmdDrawText2D
{
    GfxCmdHeader header;
    float x, y;
    float rotation; // degrees
    const Font_s *font;
    float xScale, yScale;
    uint32_t color;
    int32_t maxChars;
    uint32_t renderFlags; // GfxTextRenderFlags
    int32_t cursorPos;
    char cursorLetter;
    uint32_t glowForceColor;
    bool blink; // the whole text blinks at first, instead of appearing letter by letter
    int32_t fxBirthTime;
    int32_t fxLetterTime;
    int32_t fxDecayStartTime;
    int32_t fxDecayDuration;
    int32_t unknown_48; // 0
    float padding;      // 1, times xScale between letters
    char text[4];       // to the end of the command
};

struct GfxCmdDrawText3D
{
    GfxCmdHeader header;
    float org[3];
    const Font_s *font;
    float xPixelStep[3];
    float yPixelStep[3];
    uint32_t color;
    char text[4];
};

struct GfxCmdBlendSavedScreenBlurred
{
    GfxCmdHeader header;
    int32_t fadeMsec;
    float s0, t0, ds, dt;
    int32_t screenTimerId;
};

struct GfxCmdBlendSavedScreenFlashed
{
    GfxCmdHeader header;
    float intensityWhiteout;
    float intensityScreengrab;
    float s0, t0, ds, dt;
};

struct GfxPointVertex
{
    float xyz[3];
    uint32_t color;
};
static_assert(sizeof(GfxPointVertex) == 16);

struct GfxCmdDrawPoints
{
    GfxCmdHeader header;
    int16_t pointCount;
    uint8_t size;
    uint8_t dimensions; // 2 or 3
    GfxPointVertex verts[1];
};

struct GfxCmdDrawLines
{
    GfxCmdHeader header;
    int16_t lineCount;
    uint8_t width;
    uint8_t dimensions; // 2 or 3
    GfxPointVertex verts[1][2];
};

struct GfxCmdDrawTriangles
{
    GfxCmdHeader header;
    const Material *material;
    int32_t techType;
    int16_t indexCount;
    int16_t vertexCount;
    // xyzw[vertexCount][4], normal[vertexCount][3], color[vertexCount], st[vertexCount][2], indices[indexCount]
};

struct GfxCmdProjectionSet
{
    GfxCmdHeader header;
    int32_t projection; // 0: 2D, 1: 3D
};

struct GfxCmdDrawScaleform
{
    GfxCmdHeader header;
    void *player;
    int32_t wholeDisplay; // else x to h
    int32_t x, y, w, h;
};

struct GfxCmdArray
{
    uint8_t *cmds;
    int32_t usedTotal;
    int32_t usedCritical;
    GfxCmdHeader *lastCmd;
};

struct GfxBackEndData // 0x10C4A400, 970880 bytes in the DLL; here only what the 2D path needs
{
    GfxCmdArray commands;
    uint32_t frameCount;
    // The views, draw surfaces and dynamic meshes are in GfxSceneFrame (scene/r_scene_local.h).
    int32_t viewInfoCount;
};

extern GfxBackEndData *frontEndDataOut; // 0x10C4873C

void R_InitRenderCommands();
void R_ShutdownRenderCommands();
// The thread for the back end; without it everything is drawn in R_EndFrame.
void R_InitRenderThread();
void R_ShutdownRenderThread();

void R_BeginFrame();
void R_EndFrame();
// Draws the frame on this thread and leaves it in the frame buffer. For tools and screenshots.
void R_EndFrameWithoutSwap();
void R_IssueRenderCommands();
void R_AbortRenderCommands(); // 0x103C0540
// Stops the render thread, so that this thread may use the device; and lets it go on.
void R_SyncRenderThread();
void R_ReleaseThreadOwnership();

// Draws the screen on the render thread until the end call, while the main thread loads.
void R_BeginRemoteScreenUpdate();
void R_EndRemoteScreenUpdate();
int32_t R_EndAllRemoteScreenUpdates(); // 0x103BFE50: returns how many there were
bool R_IsInRemoteScreenUpdate();

// Commands. A null colour is white, a null material the default one.
void R_AddCmdDrawStretchPic(float x, float y, float w, float h, float s0, float t0, float s1, float t1, const float *color,
    const Material *material, uint16_t layerBit = 0);
void R_AddCmdDrawStretchPicFlipST(float x, float y, float w, float h, float s0, float t0, float s1, float t1, const float *color,
    const Material *material);
void R_AddCmdDrawStretchPicRotateXY(float x, float y, float w, float h, float s0, float t0, float s1, float t1, float angle,
    const float *color, const Material *material);
void R_AddCmdDrawStretchPicRotateST(float x, float y, float w, float h, float centerS, float centerT, float radiusST,
    float scaleFinalS, float scaleFinalT, float angle, const float *color, const Material *material, uint16_t layerBit = 0);
void R_AddCmdDrawQuadPic(const float verts[4][2], const float *color, const Material *material, uint16_t layerBit = 0);

// The text styles of the menus and the HUD.
enum GfxTextStyle : int32_t
{
    ITEM_TEXTSTYLE_NORMAL = 0,
    ITEM_TEXTSTYLE_SHADOWED = 3,
    ITEM_TEXTSTYLE_SHADOWEDMORE = 6,
    ITEM_TEXTSTYLE_MONOSPACE = 128,
};

void R_AddCmdDrawText(const char *text, int32_t maxChars, const Font_s *font, float x, float y, float xScale, float yScale,
    float rotation, const float *color, int32_t style);
void R_AddCmdDrawTextWithCursor(const char *text, int32_t maxChars, const Font_s *font, float x, float y, float xScale,
    float yScale, float rotation, const float *color, int32_t style, int32_t cursorPos, char cursor);
// Text in a ring of charPoolSize characters. Returns the command, or null when it did not fit.
GfxCmdDrawText2D *R_AddCmdDrawConsoleText(const char *textPool, int32_t charPoolSize, int32_t firstChar, int32_t charCount,
    const Font_s *font, float x, float y, float xScale, float yScale, const float *color, int32_t style);
GfxCmdDrawText2D *R_AddCmdDrawConsoleTextPulseFX(const char *textPool, int32_t charPoolSize, int32_t firstChar,
    int32_t charCount, const Font_s *font, float x, float y, float xScale, float yScale, const float *color, int32_t style,
    int32_t fxBirthTime, int32_t fxLetterTime, int32_t fxDecayStartTime, int32_t fxDecayDuration, bool blink);

void R_AddCmdClearScreen(float depth); // 0x103BF970: the colour, black
void R_AddCmdSetViewportValues(int32_t width, int32_t height); // 0x103BF9F0: from the top left corner
void R_AddCmdSaveScreen(int32_t screenTimerId);
void R_AddCmdBlendSavedScreenShockBlurred(int32_t fadeMsec, float s0, float t0, float ds, float dt, int32_t screenTimerId);
void R_AddCmdBlendSavedScreenShockFlashed(float intensityWhiteout, float intensityScreengrab, float s0, float t0, float ds, float dt);
void R_AddCmdProjectionSet2D();
void R_AddCmdDrawScaleform(void *player, float x, float y, float w, float h);
void R_AddDebugLine(const float *start, const float *end, const float *color, bool depthTest, int32_t duration);
void R_DrawDebugLines(IDirect3DDevice9 *device);

} // namespace qos
