#include "avm1_fonts.h"

#include <iterator>
#include <memory>

#include "../gfx_host.h"
#include "../movie/gfx_movie_def.h"

namespace gfx::avm1
{
    constexpr int FontCount = 5;

    struct LanguageFonts
    {
        int language; // -1: every other one
        bool oneMovie; // all fonts are in cmfont_glyphs
        const char *names[FontCount];
    };

    // The table at 0x105618e8.
    static const LanguageFonts Languages[] = {
        {6, false, {"Plumb", "Myriad Pro Cond", "AGOpus", "Myriad Pro Cond", "Myriad Pro Cond"}}, // Russian
        {7,
         false,
         {"MyersSans Bold", "LoxleySansLining Bold", "LoxleySansLining Medium", "MinervaModern Bold",
          "MyersSans Bold"}}, // Polish
        {8,
         true,
         {"Aaux ProBold", "LoxleySansLiningB Bold", "Minerva ModernBold", "LoxleySansLiningB Medium",
          "LoxleySansLiningB Bold"}}, // Korean
        {10,
         true,
         {"Aaux ProBold", "LoxleySansLiningB Bold", "Minerva ModernBold", "LoxleySansLiningB Medium",
          "LoxleySansLiningB Bold"}}, // Japanese
        {-1,
         false,
         {"Aaux ProBold", "LoxleySansLiningB Bold", "Minerva ModernBold", "LoxleySansLiningB Medium",
          "LoxleySansLiningB Bold"}},
    };

    static bool AddGlyphs(movie::FontLibrary &library, const std::string &path)
    {
        const uint8_t *data = nullptr;
        size_t size = 0;
        if (!Host_ReadFile(path.c_str(), &data, &size))
        {
            Host_Warning("gfx: no font file %s", path.c_str());
            return false;
        }
        std::shared_ptr<const movie::MovieDef> def = movie::MovieDef::Load(data, size, path.c_str());
        Host_FreeFile(data);
        if (!def)
            return false;
        library.AddFontsFrom(std::move(def));
        return true;
    }

    bool LoadMenuFonts(movie::FontLibrary &library, std::string folder, int language)
    {
        if (!folder.empty() && folder.back() != '/' && folder.back() != '\\')
            folder += '/';
        const LanguageFonts *fonts = std::end(Languages) - 1;
        for (const LanguageFonts &entry : Languages)
            if (entry.language == language)
                fonts = &entry;
        bool complete = true;
        if (fonts->oneMovie)
            complete = AddGlyphs(library, folder + "cmfont_glyphs.gfx");
        else
            for (int i = 1; i <= FontCount; i++)
                complete = AddGlyphs(library, folder + "cmfont" + std::to_string(i) + "_glyphs.gfx") && complete;
        for (int i = 0; i < FontCount; i++)
            library.MapFont("Font" + std::to_string(i + 1) + "Flash", fonts->names[i],
                            movie::FontLibrary::MapStyle::Original);
        return complete;
    }
}
