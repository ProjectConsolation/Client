#include "r_gfx.h"

#include "database/zone/zone_registry.h"
#include "universal/snap_float.h"

#include <cctype>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

namespace qos
{

static uint32_t DecodeLetter(uint8_t first, uint8_t second, int32_t *usedCount)
{
    if (g_gfxHost.decodeLetter)
        return g_gfxHost.decodeLetter(first, second, usedCount);
    *usedCount = 1;
    return first;
}

uint32_t R_ReadCharFromString(const char **text)
{
    int32_t usedCount = 1;
    const uint8_t first = (uint8_t)(*text)[0];
    const uint32_t letter = DecodeLetter(first, first ? (uint8_t)(*text)[1] : 0, &usedCount);
    *text += usedCount;
    return letter;
}

bool R_IsColorCode(const char *afterCaret)
{
    return *afterCaret >= '0' && *afterCaret <= '9';
}

static bool IsIconCode(const char *afterCaret)
{
    return *afterCaret == 1 || *afterCaret == 2;
}

// jb_mp_s: 0x103C9A30
int32_t R_PrintStrlen(const char *text)
{
    if (!text)
        return 0;
    int32_t length = 0;
    while (*text)
    {
        const uint32_t letter = R_ReadCharFromString(&text);
        if (letter == '^' && R_IsColorCode(text))
            ++text;
        else if (letter != '\n' && letter != '\r')
            ++length;
    }
    return length;
}

Font_s *R_RegisterFont(const char *name)
{
    return DB_FindXAsset<Font_s>(ASSET_TYPE_FONT, name);
}

// jb_mp_s: 0x1037CCB0
int32_t R_TextHeight(const Font_s *font)
{
    return font->pixelHeight;
}

// The first 96 glyphs are the letters 32 to 127, the others are sorted. jb_mp_s: 0x1037CCF0
const Glyph *R_GetCharacterGlyph(const Font_s *font, uint32_t letter)
{
    constexpr int32_t directGlyphCount = 96;
    constexpr int32_t missingGlyph = '.' - 32;
    if (letter - 32 < directGlyphCount)
        return &font->glyphs[letter - 32];
    int32_t bottom = directGlyphCount;
    int32_t top = font->glyphCount - 1;
    while (bottom <= top)
    {
        const int32_t middle = (bottom + top) / 2;
        const Glyph *glyph = &font->glyphs[middle];
        if (glyph->letter == letter)
            return glyph;
        if (glyph->letter < letter)
            bottom = middle + 1;
        else
            top = middle - 1;
    }
    return &font->glyphs[missingGlyph];
}

// The width of ^\x01 and ^\x02: their first byte is the width in 32nds of the text height, plus 16.
static int32_t GetIconWidth(const Font_s *font, char width)
{
    return (font->pixelHeight * (width - 16) + 16) / 32;
}

// jb_mp_s: 0x1037CFA0
int32_t R_TextWidth(const char *text, int32_t maxChars, const Font_s *font)
{
    if (maxChars <= 0)
        maxChars = 0x7FFFFFFF;
    int32_t maxWidth = 0;
    int32_t width = 0;
    int32_t count = 0;
    while (*text && count < maxChars)
    {
        const uint32_t letter = R_ReadCharFromString(&text);
        if (letter == '\r' || letter == '\n')
        {
            width = 0;
        }
        else if (letter == '^' && R_IsColorCode(text))
        {
            ++text;
        }
        else if (letter == '^' && *text == 1 && !strncmp(R_DecodeTextMaterial(&text[3])->name, "qos_controller_", 15))
        {
            // SUQOS: DEVIATION - the pictures of a gamepad's buttons, so that a line with them is in the middle.
            width += GetIconWidth(font, text[1]);
            text += TEXT_ICON_BYTES;
            maxWidth = width > maxWidth ? width : maxWidth;
            ++count;
        }
        else
        {
            // Unlike the drawing code, this does not know the icons.
            width += R_GetCharacterGlyph(font, letter)->dx;
            if (maxWidth < width)
                maxWidth = width;
            ++count;
        }
    }
    return maxWidth;
}

// jb_mp_s: 0x1037CD80
int32_t R_ConsoleTextWidth(const char *textPool, int32_t charPoolSize, int32_t firstChar, int32_t charCount, const Font_s *font)
{
    const int32_t mask = charPoolSize - 1;
    const int32_t end = (firstChar + charCount) & mask;
    int32_t width = 0;
    int32_t pos = firstChar;
    while (pos != end)
    {
        int32_t usedCount = 1;
        const uint32_t letter = DecodeLetter((uint8_t)textPool[pos], (uint8_t)textPool[(pos + 1) & mask], &usedCount);
        pos = (pos + usedCount) & mask;
        if (letter == '^' && R_IsColorCode(&textPool[pos]))
        {
            pos = (pos + 1) & mask;
        }
        else if (letter == '^' && IsIconCode(&textPool[pos]))
        {
            width += GetIconWidth(font, textPool[(pos + 1) & mask]);
            pos = (pos + TEXT_ICON_BYTES) & mask;
        }
        else
        {
            width += R_GetCharacterGlyph(font, letter)->dx;
        }
    }
    return width;
}

// Where the next line starts. jb_mp_s: 0x1037CE60
const char *R_TextLineWrapPosition(const char *text, int32_t bufferSize, int32_t pixelsAvailable, const Font_s *font, float scale)
{
    if (bufferSize <= 0)
        bufferSize = 0x7FFFFFFF;
    const char *pos = text;
    const char *wrapPos = nullptr;
    int32_t width = 0;
    while (*pos)
    {
        const char *letterPos = pos;
        const uint32_t letter = R_ReadCharFromString(&pos);
        if (letter == '\r')
        {
            width = 0;
            continue;
        }
        if (letter == '\n')
            return pos;
        if (letter == '^' && R_IsColorCode(pos))
        {
            ++pos;
            wrapPos = letterPos;
        }
        else if (letter == '^' && IsIconCode(pos))
        {
            width += GetIconWidth(font, pos[1]);
            pos += TEXT_ICON_BYTES;
            wrapPos = letterPos;
        }
        else
        {
            width += R_GetCharacterGlyph(font, letter)->dx;
            if (letter < 0x100 && isspace((int)letter))
                wrapPos = letterPos;
        }
        if (wrapPos && (float)width * scale > (float)pixelsAvailable)
            return wrapPos;
        if (pos - text > bufferSize)
            return wrapPos ? wrapPos : letterPos;
    }
    return pos;
}

// SUQOS: DEVIATION - the DLL writes the material's address into the text. A 64-bit address does not fit
// the 4 bytes, so they are an index into this table, in base 128 with the top bits set.
static std::vector<const Material *> s_textMaterials;
static std::mutex s_textMaterialsLock;

void R_EncodeTextMaterial(char out[4], const Material *material)
{
    std::lock_guard lock(s_textMaterialsLock);
    size_t index = 0;
    while (index < s_textMaterials.size() && s_textMaterials[index] != material)
        ++index;
    if (index == s_textMaterials.size())
        s_textMaterials.push_back(material);
    for (int32_t i = 0; i < 4; ++i)
        out[i] = (char)(0x80 | ((index >> (7 * i)) & 0x7F));
}

Material *R_DecodeTextMaterial(const char *in)
{
    size_t index = 0;
    for (int32_t i = 0; i < 4; ++i)
        index |= (size_t)((uint8_t)in[i] & 0x7F) << (7 * i);
    std::lock_guard lock(s_textMaterialsLock);
    return index < s_textMaterials.size() ? const_cast<Material *>(s_textMaterials[index]) : rgp.defaultMaterial;
}

// ---- colours ----

// jb_mp_s: 0x1010F330
uint8_t R_FloatToByte(float value)
{
    const int32_t byte = SnapFloatToInt(value * 255.0f);
    if (byte >= 255)
        return 255;
    return byte <= 0 ? 0 : (uint8_t)byte;
}

uint32_t R_ConvertColorToBytes(const float *color)
{
    return R_FloatToByte(color[2]) | R_FloatToByte(color[1]) << 8 | R_FloatToByte(color[0]) << 16
        | (uint32_t)R_FloatToByte(color[3]) << 24;
}

} // namespace qos
