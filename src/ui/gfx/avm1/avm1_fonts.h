#pragma once

#include <string>

#include "../movie/gfx_text.h"

namespace gfx::avm1
{
    // Loads the glyph movies from `folder` ("scaleform/") and maps Font1Flash to Font5Flash, the names all menu movies
    // use, for a language: the index of the GameLanguage registry value. False when a glyph movie is missing.
    // jb_mp_s: 0x10001480
    bool LoadMenuFonts(movie::FontLibrary &library, std::string folder, int language);
}
