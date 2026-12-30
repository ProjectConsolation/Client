#pragma once

// SUQOS: DEVIATION - of the Client mod: pictures in consolation/images take the place of images of the zones.
// <image name>.png, .dds or .iwi, first match. Letters that no file name may have stand as %XX. The same files may lie
// in images/ of an .iwd in the folder consolation.

#include "database/zone/load_render.h"

#include <string>

namespace qos
{

void R_InitImageOverrides(const std::string &folder); // once, before the first image is loaded
// Null when there is none. Valid until the next call. Changes the size and mip settings of the image.
const GfxImageLoadDef *R_GetImageOverride(GfxImage *image);

} // namespace qos
