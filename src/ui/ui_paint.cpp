// Drawing. All positions are on the virtual 640x480 screen until ScrPlace_ApplyRect.

#include "ui_local.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

inline constexpr float SCROLLBAR_SIZE = 16.0f;
inline constexpr float SLIDER_WIDTH = 96.0f;
inline constexpr float SLIDER_HEIGHT = 16.0f;
inline constexpr float SLIDER_THUMB_WIDTH = 10.0f;
inline constexpr float SLIDER_THUMB_HEIGHT = 20.0f;
inline constexpr float LOWLIGHT_SCALE = 0.8f;
inline constexpr int32_t PULSE_DIVISOR = 75;
inline constexpr int32_t BLINK_DIVISOR = 256;

static const float colorWhite[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
static const float colorGreen[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
static const float colorMagenta[4] = { 1.0f, 0.0f, 1.0f, 1.0f };

// ---- Primitives ----

// jb_mp_s: 0x102D9C40
void UI_AssetCache()
{
    uiAssets.whiteMaterial = uii.render.registerMaterial("white");
    uiAssets.scrollBar = uii.render.registerMaterial("ui_scrollbar");
    uiAssets.scrollBarArrowDown = uii.render.registerMaterial("ui_scrollbar_arrow_dwn_a");
    uiAssets.scrollBarArrowUp = uii.render.registerMaterial("ui_scrollbar_arrow_up_a");
    uiAssets.scrollBarArrowLeft = uii.render.registerMaterial("ui_scrollbar_arrow_left");
    uiAssets.scrollBarArrowRight = uii.render.registerMaterial("ui_scrollbar_arrow_right");
    uiAssets.scrollBarThumb = uii.render.registerMaterial("ui_scrollbar_thumb");
    uiAssets.sliderBar = uii.render.registerMaterial("ui_slider2");
    uiAssets.sliderThumb = uii.render.registerMaterial("ui_sliderbutt_1");
    uiAssets.cursor = uii.render.registerMaterial("ui_cursor");
    uiAssets.bigFont = uii.render.registerFont("fonts/bigfont");
    uiAssets.objectiveFont = uii.render.registerFont("fonts/objectivefont");
    uiAssets.consoleFont = uii.render.registerFont("fonts/consolefont");
    uiAssets.boldFont = uii.render.registerFont("fonts/boldfont");
    uiAssets.textFont = uii.render.registerFont("fonts/normalfont");
    uiAssets.extraBigFont = uii.render.registerFont("fonts/extrabigfont");
    uiAssets.hudFont = uii.render.registerFont("fonts/objectivefont");
}

// jb_mp_s: 0x102D9130. 2 is tested by the callers of the DLL.
Font_s *UI_GetFontHandle(int32_t fontEnum, float scale)
{
    switch (fontEnum)
    {
    case 2:
        return uiAssets.bigFont;
    case 3:
        return uiAssets.objectiveFont;
    case 5:
        return uiAssets.consoleFont;
    case 6:
        return uiAssets.hudFont;
    default:
        break;
    }
    scale = cg_hudSplitscreenScale * scale;
    if (UI_DvarFloat("ui_smallFont") >= scale)
        return uiAssets.objectiveFont;
    const bool big = scale >= UI_DvarFloat("ui_bigFont");
    if (fontEnum == 4)
        return big ? uiAssets.boldFont : uiAssets.textFont;
    if (scale >= UI_DvarFloat("ui_extraBigFont"))
        return uiAssets.extraBigFont;
    return big ? uiAssets.bigFont : uiAssets.textFont;
}

// A text of scale 1 is 48 virtual pixels high.
static float NormalizedScale(const Font_s *font, float scale)
{
    return (float)((double)scale * 48.0 / (float)font->pixelHeight);
}

int32_t UI_TextWidth(const char *text, int32_t maxChars, Font_s *font, float scale)
{
    return (int32_t)((double)uii.render.textWidth(text, maxChars, font) * NormalizedScale(font, scale));
}

int32_t UI_TextHeight(Font_s *font, float scale)
{
    return (int32_t)((double)NormalizedScale(font, scale) * font->pixelHeight);
}

// jb_mp_s: 0x102DA1C0
void UI_DrawText(const ScreenPlacement *place, const char *text, int32_t maxChars, Font_s *font, float x, float y,
    int32_t horzAlign, int32_t vertAlign, float scale, const float *color, int32_t style)
{
    float xScale = NormalizedScale(font, scale);
    float yScale = xScale;
    ScrPlace_ApplyRect(place, &x, &y, &xScale, &yScale, horzAlign, vertAlign);
    uii.render.drawText(text, maxChars, font, floorf((float)(x + 0.5)), floorf((float)(y + 0.5)), xScale, yScale, 0.0f,
        color, style);
}

// jb_mp_s: 0x102DA060
void UI_DrawTextWithCursor(const ScreenPlacement *place, const char *text, int32_t maxChars, Font_s *font, float x,
    float y, int32_t horzAlign, int32_t vertAlign, float scale, const float *color, int32_t style, int32_t cursorPos,
    int32_t cursorChar)
{
    float xScale = NormalizedScale(font, scale);
    float yScale = xScale;
    ScrPlace_ApplyRect(place, &x, &y, &xScale, &yScale, horzAlign, vertAlign);
    uii.render.drawTextWithCursor(text, maxChars, font, floorf((float)(x + 0.5)), floorf((float)(y + 0.5)), xScale,
        yScale, 0.0f, color, style, cursorPos, cursorChar);
}

static const char *SkipSpaces(const char *text)
{
    while (isspace((uint8_t)*text))
        ++text;
    return text;
}

// jb_mp_s: 0x102CDFA0. The smallest width, in steps of 8, that still gives lineCount lines.
static int32_t FindWidthForLineCount(const char *text, Font_s *font, float normalizedScale, int32_t lineCount,
    int32_t minWidth, int32_t maxWidth)
{
    for (int32_t width = minWidth; width < maxWidth; width += 8)
    {
        int32_t lines = 0;
        for (const char *line = text; *line; ++lines)
        {
            const char *next = uii.render.textLineWrap(line, 1024, width, font, normalizedScale);
            line = SkipSpaces(next > line ? next : line + 1);
        }
        if (lines == lineCount)
            return width;
    }
    return maxWidth;
}

// jb_mp_s: 0x102CE2B0. Centred texts get lines of about the same length. textRect becomes the space that was used.
void UI_DrawWrappedText(const ScreenPlacement *place, const char *text, const rectDef_s *rect, Font_s *font, float x,
    float y, float scale, const float *color, int32_t style, int32_t textAlignMode, rectDef_s *textRect)
{
    textRect->x = x + rect->w;
    textRect->y = y;
    textRect->w = 0.0f;
    textRect->h = 0.0f;
    const float normalizedScale = NormalizedScale(font, scale);
    const float textHeight = (float)UI_TextHeight(font, scale);
    const float textWidth = (float)UI_TextWidth(text, 0, font, scale);

    const int32_t alignX = textAlignMode & ITEM_ALIGN_X_MASK;
    if (alignX)
        x += alignX == ITEM_ALIGN_CENTER ? rect->w * 0.5f : rect->w;
    switch (textAlignMode & ITEM_ALIGN_Y_MASK)
    {
    case ITEM_ALIGN_TOP:
        y += textHeight;
        break;
    case ITEM_ALIGN_MIDDLE:
        y += (rect->h + textHeight) * 0.5f;
        break;
    case ITEM_ALIGN_BOTTOM:
        y += rect->h;
        break;
    default:
        break;
    }

    int32_t lineWidth = (int32_t)rect->w;
    if (rect->w != 0.0f && textWidth > rect->w && alignX == ITEM_ALIGN_CENTER)
    {
        const int32_t lineCount = (int32_t)ceilf(textWidth / rect->w);
        lineWidth = FindWidthForLineCount(text, font, normalizedScale, lineCount,
            (int32_t)ceilf(textWidth / (float)lineCount), (int32_t)rect->w);
    }

    char line[1024];
    while (*text)
    {
        const char *next = uii.render.textLineWrap(text, sizeof(line), lineWidth, font, normalizedScale);
        if (next <= text)
            next = text + 1; // the DLL would never end
        size_t length = (size_t)(next - text);
        if (length > sizeof(line) - 1)
            length = sizeof(line) - 1;
        memcpy(line, text, length);
        line[length] = 0;
        const float width = (float)UI_TextWidth(line, 0, font, scale);
        const float lineX = alignX == ITEM_ALIGN_CENTER ? x - width * 0.5f : alignX == ITEM_ALIGN_RIGHT ? x - width : x;
        UI_DrawText(place, line, INT32_MAX, font, lineX, y, rect->horzAlign, rect->vertAlign, scale, color, style);
        y += textHeight + 5.0f;
        if (width > textRect->w)
        {
            textRect->x = lineX;
            textRect->w = width;
        }
        text = SkipSpaces(text + length);
    }
    textRect->h = y - textRect->y;
}

// jb_mp_s: 0x10302D80
void UI_DrawStretchPic(const ScreenPlacement *place, float x, float y, float w, float h, int32_t horzAlign,
    int32_t vertAlign, float s0, float t0, float s1, float t1, const float *color, Material *material)
{
    ScrPlace_ApplyRect(place, &x, &y, &w, &h, horzAlign, vertAlign);
    uii.render.drawStretchPic(x, y, w, h, s0, t0, s1, t1, color, material, 0);
}

// jb_mp_s: 0x1044FAD0. A negative size mirrors the picture.
void UI_DrawHandlePic(const ScreenPlacement *place, float x, float y, float w, float h, int32_t horzAlign,
    int32_t vertAlign, const float *color, Material *material)
{
    const bool mirrorX = !(w >= 0.0f);
    const bool mirrorY = !(h >= 0.0f);
    UI_DrawStretchPic(place, x, y, mirrorX ? -w : w, mirrorY ? -h : h, horzAlign, vertAlign, mirrorX ? 1.0f : 0.0f,
        mirrorY ? 1.0f : 0.0f, mirrorX ? 0.0f : 1.0f, mirrorY ? 0.0f : 1.0f, color, material);
}

// jb_mp_s: 0x1044F970. The part of the picture that is loaded.
void UI_DrawLoadBar(const ScreenPlacement *place, float x, float y, float w, float h, int32_t horzAlign,
    int32_t vertAlign, const float *color, Material *material)
{
    const float fraction = uii.render.loadedFraction();
    UI_DrawStretchPic(place, x, y, fraction * w, h, horzAlign, vertAlign, 0.0f, 0.0f, fraction, 1.0f, color, material);
}

// jb_mp_s: 0x1044F910
void UI_FillRect(const ScreenPlacement *place, float x, float y, float w, float h, int32_t horzAlign,
    int32_t vertAlign, const float *color)
{
    if (uiAssets.whiteMaterial)
        UI_DrawStretchPic(place, x, y, w, h, horzAlign, vertAlign, 0.0f, 0.0f, 0.0f, 0.0f, color,
            uiAssets.whiteMaterial);
}

// jb_mp_s: 0x102DBFE0
static void UI_DrawTopBottom(const ScreenPlacement *place, float x, float y, float w, float h, int32_t horzAlign,
    int32_t vertAlign, float size, const float *color)
{
    UI_DrawStretchPic(place, x, y, w, size, horzAlign, vertAlign, 0.0f, 0.0f, 0.0f, 0.0f, color,
        uiAssets.whiteMaterial);
    UI_DrawStretchPic(place, x, y + h - size, w, size, horzAlign, vertAlign, 0.0f, 0.0f, 0.0f, 0.0f, color,
        uiAssets.whiteMaterial);
}

// jb_mp_s: 0x102DC0B0
static void UI_DrawSides(const ScreenPlacement *place, float x, float y, float w, float h, int32_t horzAlign,
    int32_t vertAlign, float size, const float *color)
{
    UI_DrawStretchPic(place, x, y, size, h, horzAlign, vertAlign, 0.0f, 0.0f, 0.0f, 0.0f, color,
        uiAssets.whiteMaterial);
    UI_DrawStretchPic(place, x + w - size, y, size, h, horzAlign, vertAlign, 0.0f, 0.0f, 0.0f, 0.0f, color,
        uiAssets.whiteMaterial);
}

// jb_mp_s: 0x102DC180
void UI_DrawRect(const ScreenPlacement *place, float x, float y, float w, float h, int32_t horzAlign,
    int32_t vertAlign, float size, const float *color)
{
    UI_DrawTopBottom(place, x, y, w, h, horzAlign, vertAlign, size, color);
    UI_DrawSides(place, x, y + size, w, h - size * 2.0f, horzAlign, vertAlign, size, color);
}

// jb_mp_s: 0x102D9D80. Four quads that meet in the corners.
static void UI_DrawBeveledRect(const ScreenPlacement *place, const rectDef_s &rect, float size,
    const float *topLeftColor, const float *bottomRightColor)
{
    float x = rect.x;
    float y = rect.y;
    float w = rect.w;
    float h = rect.h;
    ScrPlace_ApplyRect(place, &x, &y, &w, &h, rect.horzAlign, rect.vertAlign);
    float zeroX = 0.0f;
    float zeroY = 0.0f;
    float sizeX = size;
    float sizeY = size;
    ScrPlace_ApplyRect(place, &zeroX, &zeroY, &sizeX, &sizeY, rect.horzAlign, rect.vertAlign);

    const float right = x + w;
    const float bottom = y + h;
    const float innerLeft = x + sizeX;
    const float innerTop = y + sizeY;
    const float innerRight = right - sizeX;
    const float innerBottom = bottom - sizeY;
    const float top[4][2] = { { x, y }, { right, y }, { innerRight, innerTop }, { innerLeft, innerTop } };
    const float left[4][2] = { { x, y }, { innerLeft, innerTop }, { innerLeft, innerBottom }, { x, bottom } };
    const float low[4][2] = { { x, bottom }, { innerLeft, innerBottom }, { innerRight, innerBottom },
        { right, bottom } };
    const float side[4][2] = { { right, y }, { right, bottom }, { innerRight, innerBottom },
        { innerRight, innerTop } };
    uii.render.drawQuadPic(top, topLeftColor, uiAssets.whiteMaterial);
    uii.render.drawQuadPic(left, topLeftColor, uiAssets.whiteMaterial);
    uii.render.drawQuadPic(low, bottomRightColor, uiAssets.whiteMaterial);
    uii.render.drawQuadPic(side, bottomRightColor, uiAssets.whiteMaterial);
}

// jb_mp_s: 0x102DF3E0
static void UI_DrawMovie(const ScreenPlacement *place, void *movie, float x, float y, float w, float h)
{
    uii.movie.advance(uii.sys.milliseconds(), movie);
    ScrPlace_ApplyRect(place, &x, &y, &w, &h, ALIGN_SUBSCREEN, ALIGN_SUBSCREEN);
    uii.movie.draw(movie, x, y, w, h);
}

// ---- Colors and fades ----

void LerpColor(const float *a, const float *b, float *out, float t)
{
    for (int32_t i = 0; i < 4; ++i)
    {
        out[i] = (b[i] - a[i]) * t + a[i];
        if (out[i] < 0.0f)
            out[i] = 0.0f;
        else if (out[i] > 1.0f)
            out[i] = 1.0f;
    }
}

// Between a color and its darker one, about twice a second.
static void PulseColor(int32_t realTime, const float *color, float *out)
{
    float lowLight[4];
    for (int32_t i = 0; i < 4; ++i)
        lowLight[i] = color[i] * LOWLIGHT_SCALE;
    LerpColor(color, lowLight, out, (float)(sinf((float)(realTime / PULSE_DIVISOR)) * 0.5 + 0.5));
}

// jb_mp_s: 0x102CCB40. A window that has faded out is not visible any more.
static void Fade(int32_t realTime, int32_t *flags, float *alpha, float clamp, int32_t *nextTime, int32_t cycle,
    float fadeOutAmount, float fadeInAmount)
{
    if (!(*flags & (WINDOW_FADINGOUT | WINDOW_FADINGIN)) || realTime <= *nextTime)
        return;
    *nextTime = realTime + cycle;
    if (*flags & WINDOW_FADINGOUT)
    {
        *alpha -= fadeOutAmount;
        if (*alpha <= 0.0f)
            *flags &= ~(WINDOW_FADINGOUT | WINDOW_VISIBLE);
    }
    else
    {
        *alpha += fadeInAmount;
        if (*alpha >= clamp)
        {
            *flags &= ~WINDOW_FADINGIN;
            *alpha = clamp;
        }
    }
}

// The color of an item that shows the value of a dvar
static void Item_ValueColor(const UiContext *dc, const itemDef_s *item, float *color)
{
    if (Window_HasFocus(dc->localClientNum, &item->window))
        PulseColor(dc->realTime, item->parent->focusColor, color);
    else
        memcpy(color, item->window.foreColor, sizeof(float) * 4);
}

// jb_mp_s: 0x102CEEB0
void Item_TextColor(UiContext *dc, itemDef_s *item, float *color)
{
    const menuDef_t *parent = item->parent;
    Fade(dc->realTime, &item->window.dynamicFlags[dc->localClientNum], &item->window.foreColor[3], parent->fadeClamp,
        &item->window.nextTime, parent->fadeCycle, parent->fadeAmount, parent->fadeInAmount);
    if (Window_HasFocus(dc->localClientNum, &item->window))
        PulseColor(dc->realTime, parent->focusColor, color);
    else if (item->textStyle == UI_TEXTSTYLE_BLINK && !((dc->realTime / BLINK_DIVISOR) & 1))
        PulseColor(dc->realTime, item->window.foreColor, color);
    else
        memcpy(color, item->window.foreColor, sizeof(float) * 4);
    if (!Item_IsEnabled(item))
        memcpy(color, parent->disableColor, sizeof(float) * 4);
}

// ---- Windows ----

// jb_mp_s: 0x102D1A00
static void Window_Paint(UiContext *dc, windowDef_t *window, float fadeAmount, float fadeInAmount, float fadeClamp,
    float fadeCycle)
{
    const ScreenPlacement *place = &scrPlaceView[dc->localClientNum];
    const rectDef_s &outer = window->rect;
    if (ui.debugMode)
        UI_DrawRect(place, outer.x, outer.y, outer.w, outer.h, outer.horzAlign, outer.vertAlign, 1.0f, colorWhite);
    if (!window->style && !window->border)
        return;

    rectDef_s fill = outer;
    if (window->border)
    {
        fill.x += window->borderSize;
        fill.y += window->borderSize;
        fill.w -= window->borderSize + 1.0f;
        fill.h -= window->borderSize + 1.0f;
    }
    int32_t *flags = &window->dynamicFlags[dc->localClientNum];
    const float *foreColor = (*flags & WINDOW_FORECOLORSET) ? window->foreColor : nullptr;
    switch (window->style)
    {
    case WINDOW_STYLE_FILLED:
        if (window->background)
        {
            Fade(dc->realTime, flags, &window->backColor[3], fadeClamp, &window->nextTime, (int32_t)fadeCycle,
                fadeAmount, fadeInAmount);
            UI_DrawHandlePic(place, fill.x, fill.y, fill.w, fill.h, fill.horzAlign, fill.vertAlign, window->backColor,
                window->background);
        }
        else
        {
            UI_FillRect(place, fill.x, fill.y, fill.w, fill.h, fill.horzAlign, fill.vertAlign, window->backColor);
        }
        break;
    case WINDOW_STYLE_SHADER:
        UI_DrawHandlePic(place, fill.x, fill.y, fill.w, fill.h, fill.horzAlign, fill.vertAlign, foreColor,
            window->background);
        break;
    case WINDOW_STYLE_DVAR_SHADER:
        if (window->background)
            UI_DrawHandlePic(place, fill.x, fill.y, fill.w, fill.h, fill.horzAlign, fill.vertAlign, foreColor,
                window->background);
        break;
    case WINDOW_STYLE_LOADBAR:
        UI_DrawLoadBar(place, fill.x, fill.y, fill.w, fill.h, fill.horzAlign, fill.vertAlign, foreColor,
            window->background);
        break;
    default:
        break;
    }

    const float *borderColor = window->borderColor;
    switch (window->border)
    {
    case WINDOW_BORDER_FULL:
        UI_DrawRect(place, outer.x, outer.y, outer.w, outer.h, outer.horzAlign, outer.vertAlign, window->borderSize,
            borderColor);
        break;
    case WINDOW_BORDER_HORZ:
        UI_DrawTopBottom(place, outer.x, outer.y, outer.w, outer.h, outer.horzAlign, outer.vertAlign,
            window->borderSize, borderColor);
        break;
    case WINDOW_BORDER_VERT:
        UI_DrawSides(place, outer.x, outer.y, outer.w, outer.h, outer.horzAlign, outer.vertAlign, window->borderSize,
            borderColor);
        break;
    case WINDOW_BORDER_RAISED:
    case WINDOW_BORDER_SUNKEN:
    {
        const float scale = UI_DvarFloat("ui_borderLowLightScale");
        const float lowLight[4] = { borderColor[0] * scale, borderColor[1] * scale, borderColor[2] * scale,
            borderColor[3] };
        const bool raised = window->border == WINDOW_BORDER_RAISED;
        UI_DrawBeveledRect(place, outer, window->borderSize, raised ? borderColor : lowLight,
            raised ? lowLight : borderColor);
        break;
    }
    default:
        break;
    }
}

// ---- Texts ----

// jb_mp_s: 0x102CF360. The rect stays until Menu_UpdatePosition clears it, but for aligned texts that can change.
void Item_SetTextExtents(int32_t localClientNum, itemDef_s *item, const char *text)
{
    const int32_t alignX = item->textAlignMode & ITEM_ALIGN_X_MASK;
    const bool isOwnerDraw = item->type == ITEM_TYPE_OWNERDRAW;
    const bool hasDvar = !isOwnerDraw && item->dvar;
    rectDef_s *rect = &item->textRect[localClientNum];
    if (!(alignX && (isOwnerDraw || hasDvar)) && rect->w != 0.0f)
        return;

    Font_s *font = UI_GetFontHandle(item->fontEnum, item->textscale);
    const float width = (float)UI_TextWidth(text, 0, font, item->textscale);
    const float height = (float)UI_TextHeight(font, item->textscale);
    float x = item->textalignx;
    if (alignX)
    {
        float free = item->window.rect.w - width;
        if (isOwnerDraw)
            free -= (float)UI_OwnerDrawWidth(item->window.ownerDraw, font, item->textscale);
        else if (hasDvar && Item_IsTextField(item))
            free -= (float)UI_TextWidth(uii.dvar.getString(item->dvar), 0, font, item->textscale);
        x += alignX == ITEM_ALIGN_CENTER ? free * 0.5f : free;
    }
    float y = item->textaligny;
    switch (item->textAlignMode & ITEM_ALIGN_Y_MASK)
    {
    case ITEM_ALIGN_TOP:
        y += height;
        break;
    case ITEM_ALIGN_MIDDLE:
        y += (item->window.rect.h + height) * 0.5f;
        break;
    case ITEM_ALIGN_BOTTOM:
        y += item->window.rect.h;
        break;
    default:
        break;
    }
    if (item->window.border)
    {
        x += item->window.borderSize;
        y += item->window.borderSize;
    }
    rect->x = item->window.rect.x + x;
    rect->y = item->window.rect.y + y;
    rect->w = width;
    rect->h = height;
    rect->horzAlign = item->window.rect.horzAlign;
    rect->vertAlign = item->window.rect.vertAlign;
}

// jb_mp_s: 0x102CE710
static void Item_Text_AutoWrapped_Paint(int32_t client, itemDef_s *item, const char *text, const float *color)
{
    float x = item->textalignx;
    float y = item->textaligny;
    if (item->window.border)
    {
        x += item->window.borderSize;
        y += item->window.borderSize;
    }
    UI_DrawWrappedText(&scrPlaceView[client], text, &item->window.rect,
        UI_GetFontHandle(item->fontEnum, item->textscale), item->window.rect.x + x, item->window.rect.y + y,
        item->textscale, color, item->textStyle, item->textAlignMode, &item->textRect[client]);
}

// jb_mp_s: 0x102D1310
static void Item_Text_Paint(UiContext *dc, itemDef_s *item)
{
    const int32_t client = dc->localClientNum;
    char value[1024];
    const char *text = item->text;
    if (!text)
    {
        if (item->textExp.numEntries)
        {
            text = GetExpressionResultString(client, &item->textExp);
        }
        else if (item->dvar)
        {
            UI_StringCopy(value, uii.dvar.getString(item->dvar), sizeof(value));
            text = value;
        }
        else
        {
            return;
        }
    }
    if (*text == '@')
        text = UI_SafeTranslateString(text + 1);
    if (!*text)
        return;
    float color[4];
    Item_TextColor(dc, item, color);
    Item_SetTextExtents(client, item, text);
    if (item->window.staticFlags & WINDOW_AUTOWRAPPED)
    {
        Item_Text_AutoWrapped_Paint(client, item, text, color);
        return;
    }
    const rectDef_s &textRect = item->textRect[client];
    UI_DrawText(&scrPlaceView[client], text, INT32_MAX, UI_GetFontHandle(item->fontEnum, item->textscale), textRect.x,
        textRect.y, item->window.rect.horzAlign, item->window.rect.vertAlign, item->textscale, color, item->textStyle);
}

// jb_mp_s: 0x102D1FE0. The text of the item is a label before the field.
static void Item_TextField_Paint(UiContext *dc, itemDef_s *item)
{
    const editFieldDef_s *edit = Item_GetEditFieldDef(item);
    if (!edit)
        return;
    const int32_t client = dc->localClientNum;
    Item_Text_Paint(dc, item);

    char value[1024]{};
    if (item->dvar)
    {
        if (item->type != ITEM_TYPE_DECIMALFIELD)
        {
            UI_StringCopy(value, uii.dvar.getString(item->dvar), sizeof(value));
        }
        else if (uii.dvar.exists(item->dvar) && uii.dvar.type(item->dvar) == UI_DVAR_FLOAT)
        {
            // 0x103F5EA0
            UI_StringCopy(value, va_ui("%.*f", 2, UI_DvarFloat(item->dvar)), sizeof(value));
            if (char *point = strchr(value, '.'))
                *point = (char)uii.sys.decimalSeparator();
        }
    }
    Item_SetTextExtents(client, item, value);
    float color[4];
    Item_ValueColor(dc, item, color);

    const float gap = item->text && *item->text ? 8.0f : 0.0f;
    const rectDef_s &textRect = item->textRect[client];
    const float x = textRect.w + textRect.x + gap;
    const int32_t maxChars = edit->maxPaintChars ? edit->maxPaintChars : INT32_MAX;
    const char *text = &value[edit->paintOffset];
    Font_s *font = UI_GetFontHandle(item->fontEnum, item->textscale);
    const ScreenPlacement *place = &scrPlaceView[client];
    if (ui.editingField && item == ui.editItem)
        UI_DrawTextWithCursor(place, text, maxChars, font, x, textRect.y, textRect.horzAlign, textRect.vertAlign,
            item->textscale, color, item->textStyle, item->cursorPos[client] - edit->paintOffset,
            uii.key.getOverstrikeMode(client) ? '_' : '|');
    else
        UI_DrawText(place, text, maxChars, font, x, textRect.y, textRect.horzAlign, textRect.vertAlign,
            item->textscale, color, item->textStyle);
}

// jb_mp_s: 0x102D1F80
static void Item_YesNo_Paint(UiContext *dc, itemDef_s *item)
{
    const bool yes = item->dvar && UI_DvarFloat(item->dvar) != 0.0f;
    item->text = UI_SafeTranslateString(yes ? "EXE_YES" : "EXE_NO");
    Item_Text_Paint(dc, item);
}

// jb_mp_s: 0x102D1F60
static void Item_Multi_Paint(UiContext *dc, itemDef_s *item)
{
    item->text = Item_Multi_Setting(item);
    Item_Text_Paint(dc, item);
}

// jb_mp_s: 0x102D1F40
static void Item_DvarEnum_Paint(UiContext *dc, itemDef_s *item)
{
    item->text = Item_DvarEnum_Setting(item);
    Item_Text_Paint(dc, item);
}

// jb_mp_s: 0x102D1EC0
static void Item_Bind_Paint(UiContext *dc, itemDef_s *item)
{
    char text[256]{};
    if (ui.waitingForKey && ui.bindItem == item)
    {
        item->text = "@MENU_BIND_KEY_PENDING";
    }
    else
    {
        if (item->dvar)
            UI_GetKeyBindingLocalizedString(dc->localClientNum, item->dvar, text, false);
        item->text = text;
    }
    Item_Text_Paint(dc, item);
    item->text = "";
}

// ---- The other items ----

// jb_mp_s: 0x102D0DC0
static void Item_Slider_Paint(UiContext *dc, itemDef_s *item)
{
    float color[4];
    Item_ValueColor(dc, item, color);
    const rectDef_s &rect = item->window.rect;
    float x = item->textalignx + rect.x;
    float y = item->textaligny + rect.y;
    const int32_t alignX = item->textAlignMode & ITEM_ALIGN_X_MASK;
    if (alignX)
        x += alignX == ITEM_ALIGN_CENTER ? (rect.w - SLIDER_WIDTH) * 0.5f : rect.w - SLIDER_WIDTH;
    const int32_t alignY = item->textAlignMode & ITEM_ALIGN_Y_MASK;
    if (alignY == ITEM_ALIGN_BOTTOM)
        y += rect.h - SLIDER_HEIGHT;
    else if (alignY == ITEM_ALIGN_MIDDLE)
        y += (rect.h - SLIDER_HEIGHT) * 0.5f;
    const ScreenPlacement *place = &scrPlaceView[dc->localClientNum];
    UI_DrawHandlePic(place, x, y, SLIDER_WIDTH, SLIDER_HEIGHT, rect.horzAlign, rect.vertAlign, color,
        uiAssets.sliderBar);
    UI_DrawHandlePic(place, Item_Slider_ThumbPosition(item) - SLIDER_THUMB_WIDTH * 0.5f, y - 2.0f, SLIDER_THUMB_WIDTH,
        SLIDER_THUMB_HEIGHT, rect.horzAlign, rect.vertAlign, color, uiAssets.sliderThumb);
}

// jb_mp_s: 0x102D25C0
static void Item_OwnerDraw_Paint(UiContext *dc, itemDef_s *item)
{
    const int32_t client = dc->localClientNum;
    float color[4];
    Item_TextColor(dc, item, color);
    Font_s *font = UI_GetFontHandle(item->fontEnum, item->textscale);
    rectDef_s rect = item->window.rect;
    float textX = item->textalignx;
    if (item->text)
    {
        // The owner draw stands behind the text.
        Item_Text_Paint(dc, item);
        const rectDef_s &textRect = item->textRect[client];
        rect.x = textRect.w + textRect.x + (*item->text ? 8.0f : 0.0f);
        textX = 0.0f;
    }
    UI_OwnerDraw(client, rect, textX, item->textaligny, item->window.ownerDraw, item->alignment, font, item->textscale,
        color, item->window.background, item->textStyle, item->textAlignMode, item->parent->window.rect);
}

// jb_mp_s: 0x102D2CA0
static void Item_GameMsgWindow_Paint(UiContext *dc, itemDef_s *item)
{
    if (!uii.client.isIngame())
        return;
    if ((uint32_t)item->gameMsgWindowIndex >= 4)
    {
        UI_Error(UI_ERR_DROP, "Game message window index %d is not valid. Must be in [0, %d).",
            item->gameMsgWindowIndex, 4);
        return;
    }
    if ((uint32_t)item->gameMsgWindowMode >= 4)
    {
        UI_Error(UI_ERR_DROP, "Game message window mode %d is not valid.", item->gameMsgWindowMode);
        return;
    }
    const rectDef_s &rect = item->window.rect;
    uii.client.drawGameMessageWindow(dc->localClientNum, item->gameMsgWindowIndex, (int32_t)rect.x, (int32_t)rect.y,
        rect.horzAlign, rect.vertAlign, UI_GetFontHandle(item->fontEnum, item->textscale), item->textscale,
        item->window.foreColor, item->textStyle, item->textAlignMode, item->gameMsgWindowMode);
}

// jb_mp_s: 0x102D54D0. A size of 0 is the size of the movie.
static void Item_Scaleform_Paint(UiContext *dc, itemDef_s *item)
{
    if (!UI_DvarBool("sf_enable") || !item->text)
        return;
    void *movie = uii.movie.find(item->text);
    if (!movie)
        return;
    int32_t width = 0;
    int32_t height = 0;
    uii.movie.getSize(movie, &width, &height);
    const rectDef_s &rect = item->window.rect;
    UI_DrawMovie(&scrPlaceView[dc->localClientNum], movie, rect.x, rect.y, rect.w == 0.0f ? (float)width : rect.w,
        rect.h == 0.0f ? (float)height : rect.h);
}

// ---- List boxes ----

// jb_mp_s: 0x102D4660
static void Item_ListBox_PaintCell(UiContext *dc, itemDef_s *item, int32_t row, int32_t column, int32_t maxChars,
    int32_t alignment, float x, float y, float w, float h)
{
    const int32_t client = dc->localClientNum;
    const ScreenPlacement *place = &scrPlaceView[client];
    const rectDef_s &rect = item->window.rect;
    Material *handle = nullptr;
    const char *text = UI_FeederItemText(client, item, item->special, row, column, &handle);
    float color[4];
    UI_FeederItemColor(client, item, item->special, row, color);
    if (handle)
    {
        const float pictureColor[4] = { 1.0f, 1.0f, 1.0f, color[3] };
        UI_DrawHandlePic(place, x, y, w, h, rect.horzAlign, rect.vertAlign, pictureColor, handle);
        return;
    }
    if (!text)
        return;
    Font_s *font = UI_GetFontHandle(item->fontEnum, item->textscale);
    float offset = 0.0f;
    if (alignment == ITEM_ALIGN_CENTER || alignment == ITEM_ALIGN_RIGHT)
    {
        offset = w - (float)UI_TextWidth(text, maxChars, font, item->textscale);
        if (alignment == ITEM_ALIGN_CENTER)
            offset *= 0.5f;
        if (offset <= 0.0f)
            offset = 0.0f;
    }
    UI_DrawText(place, text, maxChars, font, offset + x + item->textalignx, y + h + item->textaligny, rect.horzAlign,
        rect.vertAlign, item->textscale, color, item->textStyle);
}

// jb_mp_s: 0x102D0CD0
static void Item_ListBox_PaintBackground(UiContext *dc, const itemDef_s *item, const listBoxDef_s *listBox, float x,
    float y)
{
    if (item->window.style)
        return;
    const rectDef_s &rect = item->window.rect;
    UI_FillRect(&scrPlaceView[dc->localClientNum], x + 2.0f, y + 2.0f, rect.w - SCROLLBAR_SIZE - 4.0f,
        listBox->elementHeight, rect.horzAlign, rect.vertAlign, item->window.backColor);
}

// jb_mp_s: 0x102D1170
static void Item_ListBox_PaintHighlight(UiContext *dc, const itemDef_s *item, const listBoxDef_s *listBox, float x,
    float y)
{
    const ScreenPlacement *place = &scrPlaceView[dc->localClientNum];
    const rectDef_s &rect = item->window.rect;
    UI_FillRect(place, x + 2.0f, y + 2.0f, rect.w - SCROLLBAR_SIZE - 4.0f, listBox->elementHeight, rect.horzAlign,
        rect.vertAlign, item->window.outlineColor);
    UI_DrawRect(place, x + 1.0f, y + 1.0f, rect.w - SCROLLBAR_SIZE - 3.0f, listBox->elementHeight + 1.0f,
        rect.horzAlign, rect.vertAlign, 1.0f, listBox->selectBorder);
    if (listBox->selectIcon && !listBox->notselectable)
    {
        const float size = listBox->elementHeight - 4.0f;
        UI_DrawHandlePic(place, x + 4.0f, y + 4.0f, size, size, rect.horzAlign, rect.vertAlign, nullptr,
            listBox->selectIcon);
    }
}

// jb_mp_s: 0x102D5BA0. While it is held, the thumb follows the cursor.
static float Item_ListBox_ThumbDrawPosition(UiContext *dc, const itemDef_s *item)
{
    if (ui.itemCapture == item)
    {
        const bool horizontal = (item->window.staticFlags & WINDOW_HORIZONTAL) != 0;
        const float origin = horizontal ? item->window.rect.x : item->window.rect.y;
        const float size = horizontal ? item->window.rect.w : item->window.rect.h;
        const float cursor = horizontal ? dc->cursorX : dc->cursorY;
        const float minimum = origin + SCROLLBAR_SIZE + 1.0f;
        const float maximum = size + origin - SCROLLBAR_SIZE * 2.0f - 1.0f;
        if (cursor >= minimum + SCROLLBAR_SIZE * 0.5f && maximum + SCROLLBAR_SIZE * 0.5f >= cursor)
            return cursor - SCROLLBAR_SIZE * 0.5f;
    }
    return Item_ListBox_ThumbPosition(dc->localClientNum, item);
}

static void Item_ListBox_PaintScrollBar(UiContext *dc, const itemDef_s *item, bool horizontal)
{
    const ScreenPlacement *place = &scrPlaceView[dc->localClientNum];
    const rectDef_s &rect = item->window.rect;
    float x = horizontal ? rect.x + 1.0f : rect.w + rect.x - SCROLLBAR_SIZE - 1.0f;
    float y = horizontal ? rect.h + rect.y - SCROLLBAR_SIZE - 1.0f : rect.y + 1.0f;
    float *position = horizontal ? &x : &y;
    const auto draw = [&](Material *material, float length) {
        UI_DrawHandlePic(place, x, y, horizontal ? length : SCROLLBAR_SIZE, horizontal ? SCROLLBAR_SIZE : length,
            rect.horzAlign, rect.vertAlign, nullptr, material);
    };
    draw(horizontal ? uiAssets.scrollBarArrowLeft : uiAssets.scrollBarArrowUp, SCROLLBAR_SIZE);
    *position += SCROLLBAR_SIZE - 1.0f;
    const float size = (horizontal ? rect.w : rect.h) - SCROLLBAR_SIZE * 2.0f;
    draw(uiAssets.scrollBar, size + 1.0f);
    *position += size - 1.0f;
    draw(horizontal ? uiAssets.scrollBarArrowRight : uiAssets.scrollBarArrowDown, SCROLLBAR_SIZE);
    const float lowest = *position - SCROLLBAR_SIZE - 1.0f;
    const float thumb = Item_ListBox_ThumbDrawPosition(dc, item);
    *position = thumb > lowest ? lowest : thumb;
    draw(uiAssets.scrollBarThumb, SCROLLBAR_SIZE);
}

// Pictures side by side or below each other. Their feeder is gone from the DLL, only the frame of the selected
// one is left.
static void Item_ListBox_PaintImageFrames(UiContext *dc, itemDef_s *item, listBoxDef_s *listBox, int32_t count,
    bool horizontal)
{
    const int32_t client = dc->localClientNum;
    const rectDef_s &rect = item->window.rect;
    const float element = horizontal ? listBox->elementWidth : listBox->elementHeight;
    float free = (horizontal ? rect.w : rect.h) - 2.0f;
    float x = rect.x + 1.0f;
    float y = rect.y + 1.0f;
    for (int32_t row = listBox->startPos[client]; row < count; ++row)
    {
        if (row == item->cursorPos[client])
            UI_DrawRect(&scrPlaceView[client], x, y, listBox->elementWidth - 1.0f, listBox->elementHeight - 1.0f,
                rect.horzAlign, rect.vertAlign, item->window.borderSize, item->window.borderColor);
        free -= element;
        if (!horizontal)
            ++listBox->endPos[client];
        if (element > free)
        {
            listBox->drawPadding = (int32_t)(horizontal ? free : element - free);
            break;
        }
        if (horizontal)
        {
            ++listBox->endPos[client];
            x += element;
        }
        else
        {
            y += element;
        }
    }
}

// jb_mp_s: 0x102D5D60
static void Item_ListBox_Paint(UiContext *dc, itemDef_s *item)
{
    listBoxDef_s *listBox = Item_GetListBoxDef(item);
    if (!listBox)
        return;
    const int32_t client = dc->localClientNum;
    const bool horizontal = (item->window.staticFlags & WINDOW_HORIZONTAL) != 0;
    const int32_t count = UI_FeederCount(client, item->special);
    if (!horizontal)
        UI_OverrideCursorPos(client, item);
    if (horizontal || !listBox->noScrollBars)
        Item_ListBox_PaintScrollBar(dc, item, horizontal);
    listBox->endPos[client] = listBox->startPos[client];
    if (listBox->elementStyle == 1)
    {
        Item_ListBox_PaintImageFrames(dc, item, listBox, count, horizontal);
        return;
    }
    if (horizontal)
        return;

    const float x = item->window.rect.x + 1.0f;
    float y = item->window.rect.y + 1.0f;
    float free = item->window.rect.h - 2.0f;
    for (int32_t row = listBox->startPos[client]; row < count; ++row)
    {
        Item_ListBox_PaintBackground(dc, item, listBox, x, y);
        if (row == item->cursorPos[client])
            Item_ListBox_PaintHighlight(dc, item, listBox, x, y);
        if (listBox->numColumns <= 0)
            Item_ListBox_PaintCell(dc, item, row, 0, INT32_MAX, ITEM_ALIGN_LEFT, x, y, listBox->elementWidth,
                listBox->elementHeight);
        for (int32_t column = 0; column < listBox->numColumns; ++column)
        {
            const columnInfo_s &info = listBox->columnInfo[column];
            Item_ListBox_PaintCell(dc, item, row, column, info.maxChars, info.alignment, (float)info.pos + x, y,
                (float)info.width, listBox->elementHeight);
        }
        free -= listBox->elementHeight;
        if (listBox->elementHeight > free)
        {
            listBox->drawPadding = (int32_t)((double)listBox->elementHeight - free);
            break;
        }
        ++listBox->endPos[client];
        y += listBox->elementHeight;
    }
}

// ---- Items and menus ----

static Material *RegisterMaterialLowerCase(const char *name)
{
    char lower[64];
    UI_StringCopy(lower, name, sizeof(lower));
    for (char *c = lower; *c; ++c)
        if (*c >= 'A' && *c <= 'Z')
            *c += 'a' - 'A';
    return uii.render.registerMaterial(lower);
}

// jb_mp_s: 0x102D7820
void Item_Paint(UiContext *dc, itemDef_s *item)
{
    const int32_t client = dc->localClientNum;
    menuDef_t *parent = item->parent;
    windowDef_t *window = &item->window;
    if (window->ownerDrawFlags)
        window->dynamicFlags[client] |= WINDOW_VISIBLE; // UI_OwnerDrawVisible is always true
    if ((item->dvarFlags & (DVAR_SHOW | DVAR_HIDE)) && !Item_EnableShowViaDvar(item, DVAR_SHOW))
    {
        // An item that disappears gives the focus to the next one.
        if (Window_HasFocus(client, window))
        {
            constexpr int32_t downArrow = 155;
            Menu_HandleKey(dc, parent, downArrow, true);
            Menu_HandleKey(dc, parent, downArrow, false);
        }
        return;
    }
    if (item->forecolorAExp.numEntries)
        window->foreColor[3] = GetExpressionFloat(client, &item->forecolorAExp);
    if (!Item_IsVisible(client, item))
        return;
    if (item->rectXExp.numEntries)
        window->rect.x = parent->window.rect.x + GetExpressionFloat(client, &item->rectXExp);
    if (item->rectYExp.numEntries)
        window->rect.y = parent->window.rect.y + GetExpressionFloat(client, &item->rectYExp);
    if (item->rectWExp.numEntries)
        window->rect.w = GetExpressionFloat(client, &item->rectWExp);
    if (item->rectHExp.numEntries)
        window->rect.h = GetExpressionFloat(client, &item->rectHExp);
    if (window->style == WINDOW_STYLE_DVAR_SHADER)
        window->background = RegisterMaterialLowerCase(item->dvar ? uii.dvar.getString(item->dvar) : "");
    else if (item->materialExp.numEntries)
        window->background = RegisterMaterialLowerCase(GetExpressionResultString(client, &item->materialExp));

    Window_Paint(dc, window, parent->fadeAmount, parent->fadeInAmount, parent->fadeClamp, (float)parent->fadeCycle);
    if (ui.debugMode)
    {
        const rectDef_s textRect = Item_CorrectedTextRect(client, item);
        UI_DrawRect(&scrPlaceView[client], textRect.x, textRect.y, textRect.w, textRect.h, textRect.horzAlign,
            textRect.vertAlign, 1.0f, colorGreen);
    }
    if (window->style == WINDOW_STYLE_DVAR_SHADER)
        return;
    switch (item->type)
    {
    case ITEM_TYPE_TEXT:
    case ITEM_TYPE_BUTTON:
        Item_Text_Paint(dc, item);
        break;
    case ITEM_TYPE_EDITFIELD:
    case ITEM_TYPE_NUMERICFIELD:
    case ITEM_TYPE_VALIDFILEFIELD:
    case ITEM_TYPE_DECIMALFIELD:
    case ITEM_TYPE_UPREDITFIELD:
        Item_TextField_Paint(dc, item);
        break;
    case ITEM_TYPE_LISTBOX:
        Item_ListBox_Paint(dc, item);
        break;
    case ITEM_TYPE_OWNERDRAW:
        Item_OwnerDraw_Paint(dc, item);
        break;
    case ITEM_TYPE_SLIDER:
        Item_Slider_Paint(dc, item);
        break;
    case ITEM_TYPE_YESNO:
        Item_YesNo_Paint(dc, item);
        break;
    case ITEM_TYPE_MULTI:
        Item_Multi_Paint(dc, item);
        break;
    case ITEM_TYPE_DVARENUM:
        Item_DvarEnum_Paint(dc, item);
        break;
    case ITEM_TYPE_BIND:
        Item_Bind_Paint(dc, item);
        break;
    case ITEM_TYPE_GAME_MESSAGE_WINDOW:
        Item_GameMsgWindow_Paint(dc, item);
        break;
    case ITEM_TYPE_SCALEFORM:
        Item_Scaleform_Paint(dc, item);
        break;
    default:
        break;
    }
}

// jb_mp_s: 0x102D7FE0
bool Menu_Paint(UiContext *dc, menuDef_t *menu)
{
    const int32_t client = dc->localClientNum;
    windowDef_t *window = &menu->window;
    const char *showMenuOnly = uii.dvar.getString("ui_showMenuOnly");
    if (*showMenuOnly && window->name && !UI_StringEqual(window->name, showMenuOnly))
        return false;
    if (!Menu_IsVisible(dc, menu))
        return false;
    if (menu->soundName)
        uii.sound.playByName(client, menu->soundName);
    if (menu->blurRadius != 0.0f)
        dc->blurRadiusOut = sqrtf(menu->blurRadius * menu->blurRadius + dc->blurRadiusOut * dc->blurRadiusOut);
    // The scale of this flag is 1 as well, so nothing changes on the PC.
    const bool legacyScale = (window->staticFlags & WINDOW_LEGACY_SPLITSCREEN_SCALE) != 0;
    if (legacyScale)
        cg_hudSplitscreenScale = 1.0f;
    if (menu->rectXExp.numEntries)
        window->rect.x = GetExpressionFloat(client, &menu->rectXExp);
    if (menu->rectYExp.numEntries)
        window->rect.y = GetExpressionFloat(client, &menu->rectYExp);
    Menu_UpdatePosition(client, menu);

    const ScreenPlacement *place = &scrPlaceView[client];
    if (menu->fullScreen && window->background)
        UI_DrawHandlePic(place, 0.0f, 0.0f, 640.0f, 480.0f, window->rect.horzAlign, window->rect.vertAlign, nullptr,
            window->background);
    Window_Paint(dc, window, menu->fadeAmount, menu->fadeInAmount, menu->fadeClamp, (float)menu->fadeCycle);
    for (int32_t i = 0; i < menu->itemCount; ++i)
        Item_Paint(dc, menu->items[i]);
    if (ui.debugMode)
        UI_DrawRect(place, window->rect.x, window->rect.y, window->rect.w, window->rect.h, window->rect.horzAlign,
            window->rect.vertAlign, 1.0f, colorMagenta);
    if (legacyScale)
        cg_hudSplitscreenScale = 1.0f;
    return true;
}

// jb_mp_s: 0x102CD300
static void AddToShowList(char (&text)[1024], const char *name)
{
    const size_t oldLength = strlen(text);
    UI_StringAppend(text, sizeof(text), name ? name : "");
    const char *lineEnd = text + oldLength;
    const char *lineStart = lineEnd;
    while (lineStart != text && lineStart[-1] != '\n')
        --lineStart;
    UI_StringAppend(text, sizeof(text), lineEnd - lineStart + 1 <= 80 ? ", " : ",\n  ");
}

// jb_mp_s: 0x102D8290. First the menus that are visible without being open, then the open ones from the last
// fullscreen menu on.
void Menu_PaintAll(UiContext *dc)
{
    char showList[1024]{};
    const bool wantsList = UI_DvarBool("ui_showList");
    if (wantsList)
        UI_StringCopy(showList, "ui_showlist: ", sizeof(showList));
    dc->blurRadiusOut = 0.0f;
    if (ui.captureFunc)
        ui.captureFunc(dc);

    for (int32_t i = 0; i < dc->menuCount; ++i)
        if (!Menus_MenuIsInStack(dc, dc->Menus[i]) && Menu_Paint(dc, dc->Menus[i]) && wantsList)
            AddToShowList(showList, dc->Menus[i]->window.name);

    int32_t first = 0;
    for (int32_t i = dc->openMenuCount - 1; i >= 0; --i)
    {
        if (dc->menuStack[i]->fullScreen)
        {
            first = i;
            break;
        }
    }
    for (int32_t i = first; i < dc->openMenuCount; ++i)
    {
        menuDef_t *menu = dc->menuStack[i];
        if (Menu_Paint(dc, menu) && wantsList)
            AddToShowList(showList, menu->window.name);
    }

    if (ui.debugMode)
        UI_DrawText(&scrPlaceView[dc->localClientNum], va_ui("fps: %f", dc->FPS), INT32_MAX,
            UI_GetFontHandle(0, 0.5f), 5.0f, 25.0f, ALIGN_SUBSCREEN, ALIGN_SUBSCREEN, 0.5f, colorWhite,
            UI_TEXTSTYLE_NORMAL);
    if (wantsList) // 0x102CE200
    {
        static const float listColor[4] = { 0.75f, 1.0f, 0.5f, 1.0f };
        UI_DrawText(&scrPlaceFull, showList, INT32_MAX, uiAssets.objectiveFont, 0.0f, dc->FPS == 0.0f ? 320.0f : 400.0f,
            ALIGN_SUBSCREEN, ALIGN_SUBSCREEN, 0.2f, listColor, UI_TEXTSTYLE_NORMAL);
    }
}

} // namespace qos
