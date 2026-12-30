#pragma once

// The renderer of the movies, see sf_render.cpp.

#include "gfx_d3d/r_d3d.h"
#undef DrawText // the movies' renderer has a method of that name

#include "ui/gfx/movie/gfx_renderer.h"

namespace qos
{
struct Material;
}

namespace qos::sf
{

struct RecordedMovie;

// ---- the thread that runs the movies ----

// An empty list for a movie of this frame, and what fills it. Coordinates are pixels of the window. The list is valid
// until the frame has been drawn; it is the player for R_AddCmdDrawScaleform.
RecordedMovie *Render_BeginMovie();
gfx::movie::Renderer &Render_GetRecorder();
void Render_EndMovie();

// Shows another material for the images with that name. Null: the image's own one again.
void Render_SwapImage(int32_t index, const Material *material);
void Render_ClearSwappedImages();
// The size of the picture that is shown for an image. False when its name has no picture.
bool Render_GetImageSize(const char *name, int *width, int *height);

// Frees everything. The render thread may still be drawing.
void Render_Shutdown();

// ---- the thread that draws: for GfxHost::drawScaleform and GfxHost::releaseDeviceObjects ----

// jb_mp_s: 0x104501F0
void RB_DrawMovie(IDirect3DDevice9 *device, void *player, int32_t x, int32_t y, int32_t width, int32_t height);
void RB_ReleaseDeviceObjects();

} // namespace qos::sf
