#include "r_rendercmds.h"
#include "r_init.h"
#include "rb_backend.h"

#include <cmath>
#include <condition_variable>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>

namespace qos
{

// The DLL has 48 KB for each view. SUQOS: DEVIATION - twice that, because commands with pointers are larger.
constexpr int32_t RENDER_COMMAND_BUFFER_SIZE = 2 * 49152;
// Kept free for the commands a frame cannot do without.
constexpr int32_t CRITICAL_COMMAND_RESERVE = 0x2000;

GfxBackEndData *frontEndDataOut;
static GfxBackEndData s_backEndData[2];
static std::unique_ptr<uint8_t[]> s_commandBuffers[2];
static int32_t s_smpFrame;
static uint32_t s_frontEndFrameCount;

// ---- render thread ----

// SUQOS: DEVIATION - the DLL uses five events and spins on two counters (0x103B9720, 0x103C0B60,
// 0x103BFF00). One lock with the same states replaces them.
struct RenderThread
{
    std::mutex lock;
    std::condition_variable changed;
    std::thread thread;
    std::thread::id mainThread;
    std::exception_ptr error;                // from R_Error on the render thread
    const GfxBackEndData *pending = nullptr; // handed over, not drawn yet
    bool swapping = false;                   // drawn, about to be shown
    bool stopped = true;                     // the main thread owns the device
    bool quit = false;
    int32_t remoteUpdateNesting = 0;
    int32_t remoteUpdatesDrawn = 0;
    bool inRemoteUpdate = false;
};
static RenderThread s_render;

static bool IsRenderThread()
{
    return s_render.thread.joinable() && std::this_thread::get_id() == s_render.thread.get_id();
}

static bool CanUseRenderThread()
{
    return s_render.thread.joinable() && rdv.r_smp_backend_allowed.current.enabled;
}

// An error on the render thread ends the frame there and is raised again on the main thread, which is the one
// that can leave the match.
template <typename Function>
static void RunAndKeepError(Function function)
{
    try
    {
        function();
    }
    catch (...)
    {
        std::lock_guard lock(s_render.lock);
        if (!s_render.error)
            s_render.error = std::current_exception();
    }
}

static void RaiseRenderThreadError()
{
    std::exception_ptr error;
    {
        std::lock_guard lock(s_render.lock);
        std::swap(error, s_render.error);
    }
    if (error)
        std::rethrow_exception(error);
}

// jb_mp_s: 0x103B9720
static void RB_RenderThread()
{
    std::unique_lock lock(s_render.lock);
    for (;;)
    {
        s_render.changed.wait(lock, [] {
            return s_render.quit || (!s_render.stopped && (s_render.pending || s_render.remoteUpdateNesting > 0));
        });
        if (s_render.quit)
            return;
        if (s_render.pending)
        {
            const GfxBackEndData *data = s_render.pending;
            lock.unlock();
            RunAndKeepError([data] { RB_ExecuteRenderCommands(data); });
            lock.lock();
            // The main thread may go on with the next frame while this one is shown.
            s_render.swapping = true;
            s_render.pending = nullptr;
            s_render.changed.notify_all();
            lock.unlock();
            RunAndKeepError(RB_SwapBuffers);
            lock.lock();
            s_render.swapping = false;
            s_render.changed.notify_all();
            continue;
        }
        s_render.inRemoteUpdate = true;
        while (s_render.remoteUpdateNesting > 0 && !s_render.quit)
        {
            lock.unlock();
            if (g_gfxHost.updateRemoteScreen)
                RunAndKeepError(g_gfxHost.updateRemoteScreen);
            else
                Sleep(1);
            lock.lock();
            ++s_render.remoteUpdatesDrawn;
            s_render.changed.notify_all();
        }
        s_render.inRemoteUpdate = false;
        s_render.changed.notify_all();
    }
}

// jb_mp_s: 0x103BF110
void R_InitRenderThread()
{
    s_render.mainThread = std::this_thread::get_id();
    if (s_render.thread.joinable() || !rdv.r_smp_backend_allowed.current.enabled)
        return;
    R_Printf(CON_CHANNEL_GFX, "Trying SMP acceleration...\n");
    s_render.quit = false;
    s_render.stopped = true;
    try
    {
        s_render.thread = std::thread(RB_RenderThread);
    }
    catch (const std::system_error &)
    {
        R_Error(GFX_ERR_FATAL, "Failed to create render thread");
    }
    R_Printf(CON_CHANNEL_GFX, "...succeeded.\n");
}

void R_ShutdownRenderThread()
{
    if (!s_render.thread.joinable() || IsRenderThread())
        return;
    R_SyncRenderThread();
    {
        std::lock_guard lock(s_render.lock);
        s_render.quit = true;
    }
    s_render.changed.notify_all();
    s_render.thread.join();
}

// jb_mp_s: 0x103BFED0
void R_SyncRenderThread()
{
    if (!s_render.thread.joinable() || IsRenderThread())
        return;
    std::unique_lock lock(s_render.lock);
    if (s_render.stopped)
        return;
    s_render.changed.wait(lock, [] { return !s_render.pending && !s_render.swapping && !s_render.inRemoteUpdate; });
    s_render.stopped = true;
}

// jb_mp_s: 0x103BFE90
void R_ReleaseThreadOwnership()
{
    if (!CanUseRenderThread() || !R_IsRegistered())
        return;
    {
        std::lock_guard lock(s_render.lock);
        s_render.stopped = false;
    }
    s_render.changed.notify_all();
}

static bool MayUpdateRemoteScreen()
{
    return std::this_thread::get_id() == s_render.mainThread && R_IsRegistered()
        && (!g_gfxHost.allowRemoteScreenUpdate || g_gfxHost.allowRemoteScreenUpdate());
}

// jb_mp_s: 0x103BFF00
void R_BeginRemoteScreenUpdate()
{
    if (!MayUpdateRemoteScreen())
        return;
    {
        std::lock_guard lock(s_render.lock);
        if (s_render.remoteUpdateNesting++)
            return;
        s_render.remoteUpdatesDrawn = 0;
    }
    R_ReleaseThreadOwnership();
}

// jb_mp_s: 0x103BF5C0
void R_EndRemoteScreenUpdate()
{
    // Unlike the DLL this does not ask the client's state again: what was begun must be ended.
    if (std::this_thread::get_id() != s_render.mainThread)
        return;
    std::unique_lock lock(s_render.lock);
    if (!s_render.remoteUpdateNesting)
        return;
    if (s_render.remoteUpdateNesting > 1 || !CanUseRenderThread() || s_render.stopped)
    {
        --s_render.remoteUpdateNesting;
        return;
    }
    // The screen is drawn at least once.
    s_render.changed.wait(lock, [] { return s_render.remoteUpdatesDrawn > 0; });
    s_render.remoteUpdateNesting = 0;
    s_render.changed.wait(lock, [] { return !s_render.inRemoteUpdate; });
}

// jb_mp_s: 0x103BFE50
int32_t R_EndAllRemoteScreenUpdates()
{
    int32_t count;
    {
        std::lock_guard lock(s_render.lock);
        count = s_render.remoteUpdateNesting;
    }
    for (int32_t i = 0; i < count; ++i)
        R_EndRemoteScreenUpdate();
    return count;
}

bool R_IsInRemoteScreenUpdate()
{
    std::lock_guard lock(s_render.lock);
    return s_render.inRemoteUpdate;
}

// ---- frames ----

// jb_mp_s: 0x103BFA70
static void R_ToggleSmpFrame()
{
    s_smpFrame ^= 1;
    ++s_frontEndFrameCount;
    frontEndDataOut = &s_backEndData[s_smpFrame];
    frontEndDataOut->commands = { s_commandBuffers[s_smpFrame].get(), 0, 0, nullptr };
    frontEndDataOut->frameCount = s_frontEndFrameCount;
    frontEndDataOut->viewInfoCount = 0;
}

// jb_mp_s: 0x103C0970
void R_InitRenderCommands()
{
    for (std::unique_ptr<uint8_t[]> &buffer : s_commandBuffers)
        if (!buffer)
            buffer = std::make_unique<uint8_t[]>(RENDER_COMMAND_BUFFER_SIZE);
    if (!frontEndDataOut)
        R_ToggleSmpFrame();
}

void R_ShutdownRenderCommands()
{
    frontEndDataOut = nullptr;
    for (std::unique_ptr<uint8_t[]> &buffer : s_commandBuffers)
        buffer.reset();
}

// Room for a command, or null when the frame is full.
static GfxCmdHeader *R_AllocCommand(uint16_t id, size_t size, bool critical)
{
    GfxCmdArray &list = frontEndDataOut->commands;
    const int32_t byteCount = (int32_t)((size + 7) & ~(size_t)7);
    int32_t available = RENDER_COMMAND_BUFFER_SIZE - list.usedTotal;
    if (!critical)
        available += list.usedCritical - CRITICAL_COMMAND_RESERVE;
    if (byteCount > available || byteCount > 0xFFFF)
    {
        list.lastCmd = nullptr;
        return nullptr;
    }
    GfxCmdHeader *header = (GfxCmdHeader *)(list.cmds + list.usedTotal);
    memset(header, 0, byteCount);
    header->id = id;
    header->byteCount = (uint16_t)byteCount;
    list.usedTotal += byteCount;
    if (critical)
        list.usedCritical += byteCount;
    list.lastCmd = header;
    return header;
}

template <typename Cmd>
static Cmd *R_GetCommandBuffer(uint16_t id)
{
    return (Cmd *)R_AllocCommand(id, sizeof(Cmd), false);
}

template <typename Cmd>
static Cmd *R_GetCriticalCommandBuffer(uint16_t id)
{
    return (Cmd *)R_AllocCommand(id, sizeof(Cmd), true);
}

// jb_mp_s: 0x103BFC00
static void R_AddCmdEndOfList()
{
    if (!R_AllocCommand(RC_END_OF_LIST, sizeof(GfxCmdHeader), true))
        R_Error(GFX_ERR_DROP, "The render command list is full\n");
}

// The parts that 2D drawing needs. jb_mp_s: 0x103C0D90
static void R_UpdateFrontEndDvarOptions()
{
    const bool syncChanged = R_CheckDvarModified(&rdv.r_gpuSync);
    if (R_CheckDvarModified(&rdv.r_multiGpu) || syncChanged)
        R_StoreGpuSyncOption();
}

// jb_mp_s: 0x103C0E70
void R_BeginFrame()
{
    R_UpdateFrontEndDvarOptions();
    // Here only after the start of the renderer (the DLL: 0x1038B2E0) and the load of zones. With a world, R_SortWorldMaterials does it.
    if (Material_AreTechniqueSetOverridesDirty())
        Material_OverrideTechniqueSets();
}

// jb_mp_s: 0x103C0F50, 0x103C0B60
void R_IssueRenderCommands()
{
    if (std::this_thread::get_id() == s_render.mainThread)
        RaiseRenderThreadError();
    R_AddCmdEndOfList();
    GfxBackEndData *data = frontEndDataOut;
    const bool onMainThread = std::this_thread::get_id() == s_render.mainThread;
    if (rdv.r_smp_backend.current.enabled && CanUseRenderThread() && !IsRenderThread() && !dx.deviceLost && R_IsRegistered())
    {
        R_ReleaseThreadOwnership();
        {
            // The other frame's memory is about to be written, so the one before must be drawn.
            std::unique_lock lock(s_render.lock);
            s_render.changed.wait(lock, [] { return !s_render.pending; });
            s_render.pending = data;
        }
        s_render.changed.notify_all();
        R_ToggleSmpFrame();
        return;
    }
    if (onMainThread)
        R_SyncRenderThread();
    RB_ExecuteRenderCommands(data);
    if (!dx.deviceLost)
        RB_SwapBuffers();
    else if (onMainThread)
        R_RecoverLostDevice();
    R_ToggleSmpFrame();
}

// jb_mp_s: 0x103C1050
void R_EndFrame()
{
    R_IssueRenderCommands();
}

void R_EndFrameWithoutSwap()
{
    R_AddCmdEndOfList();
    R_SyncRenderThread();
    RB_ExecuteRenderCommands(frontEndDataOut);
    R_ToggleSmpFrame();
}

// jb_mp_s: 0x103C0540
void R_AbortRenderCommands()
{
    R_EndAllRemoteScreenUpdates();
    R_SyncRenderThread();
    if (frontEndDataOut)
        R_ToggleSmpFrame();
}

// ---- commands ----

static uint32_t GetCommandColor(const float *color)
{
    return color ? R_ConvertColorToBytes(color) : COLOR_WHITE;
}

static bool Material_LooksLikeDefault(const Material *material)
{
    const Material *other = rgp.defaultMaterial;
    if (material->textureTable && other->textureTable && material->textureTable->nameHash == other->textureTable->nameHash)
        return true;
    return material->textureTable == other->textureTable && material->constantTable == other->constantTable
        && material->techniqueSet == other->techniqueSet;
}

// The checks of 0x103C0820 and 0x103C06E0: a material for surfaces is replaced by the default one.
static const Material *GetStretchPicMaterial(const Material *material, const char *function)
{
    if (!material)
        return rgp.defaultMaterial;
    const bool fogable = Material_GetTechnique(material, TECHNIQUE_LIT_BEGIN) || Material_GetTechnique(material, TECHNIQUE_EMISSIVE);
    if (fogable && !Material_LooksLikeDefault(material))
    {
        R_PrintWarning(CON_CHANNEL_GFX, "%s: NOT DRAWING WITH MATERIAL \"%s\", because it has a fogable technique.\n",
            function, material->name);
        return rgp.defaultMaterial;
    }
    if (material->stateFlags & STATE_FLAG_USES_DEPTH_BUFFER)
    {
        R_PrintWarning(CON_CHANNEL_GFX,
            "%s: NOT DRAWING WITH MATERIAL \"%s\", because it uses the depth buffer. Set materialType to 2d.\n", function, material->name);
        return rgp.defaultMaterial;
    }
    return material;
}

static void SetStretchPic(GfxCmdStretchPic *cmd, const Material *material, float x, float y, float w, float h, float s0,
    float t0, float s1, float t1, const float *color)
{
    cmd->material = material;
    cmd->x = x;
    cmd->y = y;
    cmd->w = w;
    cmd->h = h;
    cmd->s0 = s0;
    cmd->t0 = t0;
    cmd->s1 = s1;
    cmd->t1 = t1;
    cmd->color = GetCommandColor(color);
}

// jb_mp_s: 0x103C0820
void R_AddCmdDrawStretchPic(float x, float y, float w, float h, float s0, float t0, float s1, float t1, const float *color,
    const Material *material, uint16_t layerBit)
{
    material = GetStretchPicMaterial(material, "R_AddCmdDrawStretchPic");
    if (GfxCmdStretchPic *cmd = R_GetCommandBuffer<GfxCmdStretchPic>(RC_STRETCH_PIC | layerBit))
        SetStretchPic(cmd, material, x, y, w, h, s0, t0, s1, t1, color);
}

// jb_mp_s: 0x103C06E0
void R_AddCmdDrawStretchPicFlipST(float x, float y, float w, float h, float s0, float t0, float s1, float t1, const float *color,
    const Material *material)
{
    material = GetStretchPicMaterial(material, "R_AddCmdDrawStretchPicFlipST");
    if (GfxCmdStretchPic *cmd = R_GetCommandBuffer<GfxCmdStretchPic>(RC_STRETCH_PIC_FLIP_ST))
        SetStretchPic(cmd, material, x, y, w, h, s0, t0, s1, t1, color);
}

// The DLL has the drawing side (0x103B6A00) only.
void R_AddCmdDrawStretchPicRotateXY(float x, float y, float w, float h, float s0, float t0, float s1, float t1, float angle,
    const float *color, const Material *material)
{
    GfxCmdStretchPicRotateXY *cmd = R_GetCommandBuffer<GfxCmdStretchPicRotateXY>(RC_STRETCH_PIC_ROTATE_XY);
    if (!cmd)
        return;
    cmd->material = material ? material : rgp.defaultMaterial;
    cmd->x = x;
    cmd->y = y;
    cmd->w = w;
    cmd->h = h;
    cmd->s0 = s0;
    cmd->t0 = t0;
    cmd->s1 = s1;
    cmd->t1 = t1;
    cmd->color = GetCommandColor(color);
    cmd->rotation = angle;
}

// jb_mp_s: 0x103C03E0
void R_AddCmdDrawStretchPicRotateST(float x, float y, float w, float h, float centerS, float centerT, float radiusST,
    float scaleFinalS, float scaleFinalT, float angle, const float *color, const Material *material, uint16_t layerBit)
{
    GfxCmdStretchPicRotateST *cmd = R_GetCommandBuffer<GfxCmdStretchPicRotateST>(RC_STRETCH_PIC_ROTATE_ST | layerBit);
    if (!cmd)
        return;
    cmd->material = material ? material : rgp.defaultMaterial;
    cmd->x = x;
    cmd->y = y;
    cmd->w = w;
    cmd->h = h;
    cmd->centerS = centerS;
    cmd->centerT = centerT;
    cmd->radiusST = radiusST;
    cmd->scaleFinalS = scaleFinalS;
    cmd->scaleFinalT = scaleFinalT;
    cmd->color = GetCommandColor(color);
    const float turns = angle * 0.0027777778f;
    const float rotation = (turns - floorf(turns)) * 360.0f;
    cmd->rotation = rotation >= 360.0f ? rotation - 360.0f : rotation;
}

// jb_mp_s: 0x103BFF80
void R_AddCmdDrawQuadPic(const float verts[4][2], const float *color, const Material *material, uint16_t layerBit)
{
    GfxCmdDrawQuadPic *cmd = R_GetCommandBuffer<GfxCmdDrawQuadPic>(RC_DRAW_QUAD_PIC | layerBit);
    if (!cmd)
        return;
    cmd->material = material ? material : rgp.defaultMaterial;
    memcpy(cmd->verts, verts, sizeof(cmd->verts));
    cmd->color = GetCommandColor(color);
}

static uint32_t GetTextRenderFlags(int32_t style)
{
    switch (style)
    {
    case ITEM_TEXTSTYLE_SHADOWED: return TEXT_RENDERFLAG_DROPSHADOW;
    case ITEM_TEXTSTYLE_SHADOWEDMORE: return TEXT_RENDERFLAG_DROPSHADOW | TEXT_RENDERFLAG_DROPSHADOW_EXTRA;
    case ITEM_TEXTSTYLE_MONOSPACE: return TEXT_RENDERFLAG_FORCEMONOSPACE;
    default: return 0;
    }
}

static GfxCmdDrawText2D *AllocTextCommand(size_t length, const Font_s *font, float x, float y, float xScale, float yScale,
    float rotation, const float *color, int32_t maxChars, int32_t style)
{
    GfxCmdDrawText2D *cmd = (GfxCmdDrawText2D *)R_AllocCommand(RC_DRAW_TEXT_2D, offsetof(GfxCmdDrawText2D, text) + length + 1, false);
    if (!cmd)
        return nullptr;
    cmd->x = x;
    cmd->y = y;
    cmd->rotation = rotation;
    cmd->font = font;
    cmd->xScale = xScale;
    cmd->yScale = yScale;
    cmd->color = GetCommandColor(color);
    cmd->maxChars = maxChars;
    cmd->renderFlags = GetTextRenderFlags(style);
    return cmd; // the text is zero filled, so it is terminated
}

// jb_mp_s: 0x103C02B0
void R_AddCmdDrawText(const char *text, int32_t maxChars, const Font_s *font, float x, float y, float xScale, float yScale,
    float rotation, const float *color, int32_t style)
{
    if (!text[0])
        return;
    const size_t length = strlen(text);
    if (GfxCmdDrawText2D *cmd = AllocTextCommand(length, font, x, y, xScale, yScale, rotation, color, maxChars, style))
        memcpy(cmd->text, text, length);
}

// jb_mp_s: 0x103C0160
void R_AddCmdDrawTextWithCursor(const char *text, int32_t maxChars, const Font_s *font, float x, float y, float xScale,
    float yScale, float rotation, const float *color, int32_t style, int32_t cursorPos, char cursor)
{
    if (!text[0] && cursorPos < 0)
        return;
    const size_t length = strlen(text);
    GfxCmdDrawText2D *cmd = AllocTextCommand(length, font, x, y, xScale, yScale, rotation, color, maxChars, style);
    if (!cmd)
        return;
    memcpy(cmd->text, text, length);
    if (cursorPos > -1)
    {
        cmd->renderFlags |= TEXT_RENDERFLAG_CURSOR;
        cmd->cursorPos = cursorPos;
        cmd->cursorLetter = cursor;
    }
}

// jb_mp_s: 0x103C0690, 0x103C0040, 0x103BF330
GfxCmdDrawText2D *R_AddCmdDrawConsoleText(const char *textPool, int32_t charPoolSize, int32_t firstChar, int32_t charCount,
    const Font_s *font, float x, float y, float xScale, float yScale, const float *color, int32_t style)
{
    if (charCount <= 0)
        return nullptr;
    GfxCmdDrawText2D *cmd = AllocTextCommand((size_t)charCount, font, x, y, xScale, yScale, 0.0f, color, 0x7FFFFFFF, style);
    if (!cmd)
        return nullptr;
    const int32_t toEnd = charPoolSize - firstChar;
    if (charCount > toEnd)
    {
        memcpy(cmd->text, &textPool[firstChar], (size_t)toEnd);
        memcpy(&cmd->text[toEnd], textPool, (size_t)(charCount - toEnd));
    }
    else
    {
        memcpy(cmd->text, &textPool[firstChar], (size_t)charCount);
    }
    return cmd;
}

// jb_mp_s: 0x103C0600
GfxCmdDrawText2D *R_AddCmdDrawConsoleTextPulseFX(const char *textPool, int32_t charPoolSize, int32_t firstChar,
    int32_t charCount, const Font_s *font, float x, float y, float xScale, float yScale, const float *color, int32_t style,
    int32_t fxBirthTime, int32_t fxLetterTime, int32_t fxDecayStartTime, int32_t fxDecayDuration, bool blink)
{
    GfxCmdDrawText2D *cmd = R_AddCmdDrawConsoleText(textPool, charPoolSize, firstChar, charCount, font, x, y, xScale, yScale, color, style);
    if (!cmd)
        return nullptr;
    cmd->renderFlags |= TEXT_RENDERFLAG_FX_DECODE | TEXT_RENDERFLAG_PADDING;
    cmd->blink = blink;
    cmd->fxBirthTime = fxBirthTime;
    cmd->fxLetterTime = fxLetterTime;
    cmd->fxDecayStartTime = fxDecayStartTime;
    cmd->fxDecayDuration = fxDecayDuration;
    cmd->padding = 1.0f;
    return cmd;
}

// jb_mp_s: 0x103BF970
void R_AddCmdClearScreen(float depth)
{
    GfxCmdClearScreen *cmd = R_GetCriticalCommandBuffer<GfxCmdClearScreen>(RC_CLEAR_SCREEN);
    if (!cmd)
        return;
    cmd->whichToClear = D3DCLEAR_TARGET;
    cmd->depth = depth;
    cmd->color[3] = 1.0f;
}

// jb_mp_s: 0x103BF9F0
void R_AddCmdSetViewportValues(int32_t width, int32_t height)
{
    if (GfxCmdSetViewport *cmd = R_GetCriticalCommandBuffer<GfxCmdSetViewport>(RC_SET_VIEWPORT))
        cmd->viewport = { 0, 0, width, height };
}

// jb_mp_s: 0x103BF910
void R_AddCmdSaveScreen(int32_t screenTimerId)
{
    if (GfxCmdSaveScreen *cmd = R_GetCriticalCommandBuffer<GfxCmdSaveScreen>(RC_SAVE_SCREEN))
        cmd->screenTimerId = screenTimerId;
}

// jb_mp_s: 0x103BF800
void R_AddCmdBlendSavedScreenShockBlurred(int32_t fadeMsec, float s0, float t0, float ds, float dt, int32_t screenTimerId)
{
    if (fadeMsec <= 0)
        return;
    GfxCmdBlendSavedScreenBlurred *cmd = R_GetCommandBuffer<GfxCmdBlendSavedScreenBlurred>(RC_BLEND_SAVED_SCREEN_BLURRED);
    if (!cmd)
        return;
    cmd->fadeMsec = fadeMsec;
    cmd->s0 = s0;
    cmd->t0 = t0;
    cmd->ds = ds;
    cmd->dt = dt;
    cmd->screenTimerId = screenTimerId;
}

// jb_mp_s: 0x103BF760
void R_AddCmdBlendSavedScreenShockFlashed(float intensityWhiteout, float intensityScreengrab, float s0, float t0, float ds, float dt)
{
    GfxCmdBlendSavedScreenFlashed *cmd = R_GetCommandBuffer<GfxCmdBlendSavedScreenFlashed>(RC_BLEND_SAVED_SCREEN_FLASHED);
    if (!cmd)
        return;
    cmd->intensityWhiteout = intensityWhiteout;
    cmd->intensityScreengrab = intensityScreengrab;
    cmd->s0 = s0;
    cmd->t0 = t0;
    cmd->ds = ds;
    cmd->dt = dt;
}

// jb_mp_s: 0x103BF700
void R_AddCmdProjectionSet2D()
{
    if (GfxCmdProjectionSet *cmd = R_GetCommandBuffer<GfxCmdProjectionSet>(RC_PROJECTION_SET))
        cmd->projection = 0;
}

// jb_mp_s: 0x103BF670
void R_AddCmdDrawScaleform(void *player, float x, float y, float w, float h)
{
    GfxCmdDrawScaleform *cmd = R_GetCommandBuffer<GfxCmdDrawScaleform>(RC_DRAW_SCALEFORM);
    if (!cmd)
        return;
    cmd->player = player;
    cmd->wholeDisplay = 0;
    cmd->x = (int32_t)x;
    cmd->y = (int32_t)y;
    cmd->w = (int32_t)w;
    cmd->h = (int32_t)h;
}

} // namespace qos
