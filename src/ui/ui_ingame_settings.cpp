// The Client mod's settings pages of the pause menu.

#include "ui_ingame_settings.h"

#include "ui_local.h"

#include <database/db_consolation.h>
#include <database/zone/zone_registry.h>
#include <qcommon/com_base.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace qos
{

static constexpr const char *SETTINGS_ITEM_NAME = "cslNativeSettings";
static constexpr const char *LIVE_ITEM_PREFIX = "cslLive_";
static constexpr int32_t STOCK_PAGE_ITEM_COUNT = 16; // header, backdrop, separators, BACK (14) and the title (15)
static constexpr int32_t s_fpsPresets[] = { 30, 60, 85, 125, 250, 333, 0 };
static constexpr const char *s_videoDvars[] = { "r_mode", "r_rendererPreference", "sf_bx_alt_vid_quality", "r_fullscreen",
    "r_borderless", "r_aaSamples", "r_texFilterAnisoMin", "r_texFilterAnisoMax", "r_vsync", "sm_enable", "r_dlightLimit",
    "r_picmip_manual", "r_picmip", "r_picmip_bump", "r_picmip_spec", "r_lodScaleParam", "fx_marks", "vid_xpos",
    "vid_ypos" };

// The additions stay until the program ends: a script may still point at them when the menus are loaded again.
static std::vector<std::shared_ptr<void>> s_memory;
static std::deque<std::string> s_strings;
static std::unordered_map<std::string, std::array<char, 128>> s_liveTexts;
static std::map<std::string, std::string> s_video, s_originalVideo;
static std::unordered_map<std::string, float> s_lastSliderValues;
static const menuDef_t *s_lastTopMenu;

template <typename T>
static T *AllocateUi(size_t count = 1)
{
    std::shared_ptr<T[]> memory(new T[count]{});
    s_memory.push_back(memory);
    return memory.get();
}

static const char *CopyUiString(const std::string &text)
{
    return s_strings.emplace_back(text).c_str();
}

static bool HasName(const windowDef_t &window, const char *name)
{
    return window.name && !strcmp(window.name, name);
}

static menuDef_t *FindMenu(const char *name)
{
    for (int32_t i = 0; i < uiContext.menuCount; ++i)
        if (HasName(uiContext.Menus[i]->window, name))
            return uiContext.Menus[i];
    return nullptr;
}

static bool IsExtended(const menuDef_t *menu)
{
    for (int32_t i = 0; i < menu->itemCount; ++i)
        if (HasName(menu->items[i]->window, SETTINGS_ITEM_NAME))
            return true;
    return false;
}

static void AppendItems(menuDef_t *menu, const std::vector<itemDef_s *> &additions)
{
    itemDef_s **const items = AllocateUi<itemDef_s *>(menu->itemCount + additions.size());
    std::copy_n(menu->items, menu->itemCount, items);
    std::copy(additions.begin(), additions.end(), items + menu->itemCount);
    menu->items = items;
    menu->itemCount += (int32_t)additions.size();
}

static itemDef_s *CloneItem(menuDef_t *menu, const itemDef_s *source)
{
    itemDef_s *const item = AllocateUi<itemDef_s>();
    *item = *source;
    item->parent = menu;
    return item;
}

// A stock button with its font, scale and alignment. The backgrounds are items of their own.
static itemDef_s *MakeItem(menuDef_t *menu, const itemDef_s *source, float y, const char *caption, const char *action)
{
    itemDef_s *const item = CloneItem(menu, source);
    item->window.name = SETTINGS_ITEM_NAME;
    item->window.group = nullptr;
    item->window.rect = item->window.rectClient;
    item->window.rect.y = item->window.rectClient.y = y;
    item->window.style = WINDOW_STYLE_EMPTY;
    item->window.dynamicFlags[0] = WINDOW_VISIBLE;
    item->window.ownerDraw = item->window.ownerDrawFlags = 0;
    item->type = ITEM_TYPE_BUTTON;
    item->dataType = 0;
    item->typeData.data = nullptr;
    item->visibleExp = item->textExp = item->materialExp = {};
    item->rectXExp = item->rectYExp = item->rectWExp = item->rectHExp = {};
    item->forecolorAExp = {};
    std::fill(std::begin(item->textRect), std::end(item->textRect), rectDef_s{});
    item->text = caption;
    item->action = action;
    item->onAccept = nullptr;
    item->onFocus = CopyUiString("play mouse_over ; setLocalVarInt ui_highlight " + std::to_string(1000 + (int32_t)y)
        + " ; setLocalVarString ui_choicegroup \"\" ;");
    item->leaveFocus = "setLocalVarInt ui_highlight 0 ;";
    item->mouseEnterText = item->mouseExitText = item->mouseEnter = item->mouseExit = nullptr;
    item->dvar = item->dvarTest = item->enableDvar = nullptr;
    item->dvarFlags = 0;
    return item;
}

// The background of a row: two pieces that always show (16, 17 of the stock menu) and two for the row with the focus,
// whose expression compares ui_highlight with a number.
static void AddRowBackground(std::vector<itemDef_s *> &items, menuDef_t *menu, const itemDef_s *source, float y)
{
    const menuDef_t *const stock = source->parent;
    if (!stock || stock->itemCount < 20)
        return;
    for (int32_t index = 16; index < 20; ++index)
    {
        itemDef_s *const piece = CloneItem(menu, stock->items[index]);
        piece->window.rect = piece->window.rectClient;
        piece->window.rect.y = piece->window.rectClient.y = y;
        if (index >= 18)
        {
            const statement_s stockExpression = piece->visibleExp;
            if (stockExpression.numEntries != 12 || !stockExpression.entries)
                continue;
            expressionEntry *const copies = AllocateUi<expressionEntry>(12);
            piece->visibleExp.entries = AllocateUi<expressionEntry *>(12);
            for (int32_t i = 0; i < 12; ++i)
            {
                copies[i] = *stockExpression.entries[i];
                piece->visibleExp.entries[i] = &copies[i];
            }
            copies[5].data.operand.internals.intVal = 1000 + (int32_t)y;
        }
        items.push_back(piece);
    }
}

static void AddButton(
    std::vector<itemDef_s *> &items, menuDef_t *menu, const itemDef_s *source, float y, const char *caption, const char *action)
{
    AddRowBackground(items, menu, source, y);
    items.push_back(MakeItem(menu, source, y, caption, action));
}

// A row with the value of a dvar: a slider when it has a range, else a button that changes it.
static void AddRow(std::vector<itemDef_s *> &items, menuDef_t *menu, const itemDef_s *source, float y, const char *caption,
    const char *dvar, const char *action, float minimum = 0.0f, float maximum = 0.0f)
{
    const bool isSlider = maximum > minimum;
    AddRowBackground(items, menu, source, y);
    itemDef_s *const control = MakeItem(menu, source, y, caption, action);
    if (isSlider)
    {
        itemDef_s *const label = MakeItem(menu, source, y, caption, nullptr);
        label->type = ITEM_TYPE_TEXT;
        label->window.staticFlags |= WINDOW_DECORATION;
        items.push_back(label);
        editFieldDef_s *const range = AllocateUi<editFieldDef_s>();
        range->minVal = minimum;
        range->maxVal = maximum;
        range->range = maximum - minimum;
        control->text = nullptr;
        control->window.rect.w = control->window.rectClient.w = 440.0f;
        control->type = ITEM_TYPE_SLIDER;
        control->dataType = ITEM_TYPE_EDITFIELD;
        control->dvar = dvar;
        control->typeData.editField = range;
        control->textalignx = 340.0f; // as the stock sensitivity
        control->textAlignMode = ITEM_ALIGN_MIDDLE;
    }
    items.push_back(control);
    if (!dvar)
        return;
    itemDef_s *const value = MakeItem(menu, source, y, "", nullptr);
    value->window.name = CopyUiString(std::string(LIVE_ITEM_PREFIX) + dvar);
    value->window.rect.x = value->window.rectClient.x = isSlider ? 505.0f : 386.0f;
    value->window.rect.w = value->window.rectClient.w = isSlider ? 89.0f : 208.0f;
    value->window.staticFlags |= WINDOW_DECORATION;
    value->type = ITEM_TYPE_TEXT;
    value->textAlignMode = ITEM_ALIGN_MIDDLE;
    value->textalignx = 0.0f;
    value->text = s_liveTexts[dvar].data();
    items.push_back(value);
}

static menuDef_t *MakePage(const menuDef_t *stock, const char *name, const char *title, const char *back)
{
    if (uiContext.menuCount >= UI_MAX_MENUS || stock->itemCount < 22)
        return nullptr;
    menuDef_t *const menu = AllocateUi<menuDef_t>();
    *menu = *stock;
    menu->window.name = name;
    menu->onESC = CopyUiString(std::string("close ") + name + " ;");
    menu->onClose = CopyUiString(std::string("open ") + back + " ; exec updategamerprofile ;");
    menu->onOpen = "setLocalVarInt ui_highlight 0 ;";
    menu->itemCount = STOCK_PAGE_ITEM_COUNT;
    menu->items = AllocateUi<itemDef_s *>(STOCK_PAGE_ITEM_COUNT);
    for (int32_t i = 0; i < STOCK_PAGE_ITEM_COUNT; ++i)
        menu->items[i] = CloneItem(menu, stock->items[i]);
    menu->items[14]->action = menu->onESC;
    menu->items[15]->textExp = {};
    menu->items[15]->text = title;
    std::fill(std::begin(menu->cursorItem), std::end(menu->cursorItem), -1);
    // SUQOS: DEVIATION - the stock files have an ingame_graphics that no menu opens. In the mod it hides the new one, which
    // is found by its name; here the new one takes its place.
    for (int32_t i = 0; i < uiContext.menuCount; ++i)
        if (HasName(uiContext.Menus[i]->window, name))
        {
            uiContext.Menus[i] = menu;
            return menu;
        }
    uiContext.Menus[uiContext.menuCount++] = menu;
    return menu;
}

static void MakeControllerPages(const menuDef_t *gameplay, const itemDef_s *source)
{
    if (menuDef_t *const menu = MakePage(gameplay, "ingame_controller", "CONTROLLER", "ingame_controls"))
    {
        std::vector<itemDef_s *> items;
        AddRow(items, menu, source, 126, "CONTROLLER", "gpad_enabled", "exec \"toggle gpad_enabled\" ;");
        AddRow(items, menu, source, 150, "LOOK SENSITIVITY", "gpad_sensitivity",
            "exec \"toggle gpad_sensitivity 1 2 3 4 5 6 7 8 9 10\" ;");
        AddRow(items, menu, source, 174, "LOOK INVERSION", "input_invertPitch", "exec \"toggle input_invertPitch\" ;");
        AddRow(items, menu, source, 198, "BUTTON LAYOUT", "gpad_buttonsConfig",
            "exec \"toggle gpad_buttonsConfig buttons_default buttons_tactical buttons_default_alt buttons_tactical_alt\" ;"
            " exec bindgpbuttonsconfigs ;");
        AddRow(items, menu, source, 222, "STICK LAYOUT", "gpad_sticksConfig",
            "exec \"toggle gpad_sticksConfig thumbstick_default thumbstick_southpaw thumbstick_legacy"
            " thumbstick_legacysouthpaw\" ; exec bindgpsticksconfigs ;");
        AddRow(items, menu, source, 246, "CONTROLLER ICONS", "ui_controllerIcons",
            "exec \"toggle ui_controllerIcons auto xbox ps3\" ;");
        AddRow(items, menu, source, 270, "RUMBLE", "gpad_rumble", "exec \"toggle gpad_rumble\" ;");
        AddRow(items, menu, source, 294, "INNER DEADZONE", "gpad_stick_deadzone_min", nullptr, 0.0f, 1.0f);
        AddRow(items, menu, source, 318, "TRIGGER DEADZONE", "gpad_button_deadzone", nullptr, 0.0f, 1.0f);
        AddRow(items, menu, source, 342, "RESET CONTROLLER", nullptr,
            "setdvar gpad_enabled 1 ; setdvar gpad_sensitivity 5 ; setdvar input_invertPitch 0 ; setdvar gpad_buttonsConfig"
            " buttons_default_alt ; setdvar gpad_sticksConfig thumbstick_default ; setdvar ui_controllerIcons auto ; setdvar"
            " gpad_rumble 1 ; setdvar gpad_stick_deadzone_min 0.2 ; setdvar gpad_button_deadzone 0.13 ; exec"
            " bindgpbuttonsconfigs ; exec bindgpsticksconfigs ;");
        AddRow(items, menu, source, 366, "CONTROLLER PICTURE", nullptr, "open ingame_controller_picture ;");
        AppendItems(menu, items);
    }
    if (menuDef_t *const menu = MakePage(gameplay, "ingame_controller_picture", "CONTROLLER", "ingame_controller"))
    {
        itemDef_s *const picture = MakeItem(menu, source, 126, nullptr, nullptr);
        picture->window.name = "cslControllerPicture";
        picture->type = ITEM_TYPE_TEXT;
        picture->window.rect = picture->window.rectClient = { 50.0f, 126.0f, 540.0f, 270.0f, 0, 0 };
        picture->window.background = nullptr;
        std::fill(std::begin(picture->window.backColor), std::end(picture->window.backColor), 1.0f);
        AppendItems(menu, { picture });
    }
}

static void MakeGraphicsPages(const menuDef_t *gameplay, const itemDef_s *source, menuDef_t *pause)
{
    menuDef_t *const menu = MakePage(gameplay, "ingame_graphics", "GRAPHICS", "ingame");
    if (!menu)
        return;
    menu->onOpen = "setLocalVarInt ui_highlight 0 ; exec \"cslIngameVideo begin\" ;";
    menu->onESC = "exec \"cslIngameVideo exit\" ;";
    menu->items[14]->action = menu->onESC;
    static constexpr struct
    {
        const char *caption, *dvar, *action;
    } s_rows[] = {
        { "VIDEO MODE", "r_mode", "mode" },
        { "VIDEO QUALITY", "r_rendererPreference", "quality" },
        { "DISPLAY MODE", "r_borderless", "display" },
        { "ANTI-ALIASING", "r_aaSamples", "aa" },
        { "ANISOTROPIC FILTERING", "r_texFilterAnisoMax", "aniso" },
        { "V-SYNC", "r_vsync", "vsync" },
        { "SHADOWS", "sm_enable", "shadows" },
        { "DYNAMIC LIGHTS", "r_dlightLimit", "lights" },
        { "TEXTURE DETAILS", "r_picmip", "textures" },
        { "MODEL DETAIL", "r_lodScaleParam", "models" },
        { "BULLET IMPACTS", "fx_marks", "marks" },
        { "RESET VIDEO POSITION", nullptr, "position" },
        { "APPLY GRAPHICS", nullptr, "apply" },
    };
    std::vector<itemDef_s *> items;
    float y = 126.0f;
    for (const auto &row : s_rows)
    {
        AddRow(items, menu, source, y, row.caption, row.dvar,
            CopyUiString(std::string("exec \"cslIngameVideo ") + row.action + "\" ;"));
        y += 22.0f;
    }
    AppendItems(menu, items);

    if (menuDef_t *const confirm = MakePage(gameplay, "ingame_video_discard", "EXIT WITHOUT SAVING?", "ingame_graphics"))
    {
        confirm->onClose = nullptr;
        items.clear();
        AddButton(items, confirm, source, 150, "YES", "exec \"cslIngameVideo discard\" ;");
        AddButton(items, confirm, source, 174, "NO", "close ingame_video_discard ;");
        AppendItems(confirm, items);
    }
    if (pause && pause->itemCount > 20 && !IsExtended(pause))
    {
        items.clear();
        AddButton(items, pause, pause->items[20], 222, "GRAPHICS", "open ingame_graphics ; close ingame ;");
        AppendItems(pause, items);
    }
}

// Once for each time that the stock menus are loaded.
static void ExtendMenus()
{
    menuDef_t *const gameplay = FindMenu("ingame_options");
    if (!gameplay || gameplay->itemCount < 27 || IsExtended(gameplay))
        return;
    const itemDef_s *const source = gameplay->items[26]; // the button of the mouse inversion
    std::vector<itemDef_s *> items;
    AddRow(items, gameplay, source, 246, "FOV", "cg_fov", nullptr, 65.0f, 160.0f);
    AddRow(items, gameplay, source, 268, "MAXIMUM FPS", "ui_cslFpsSlider", nullptr, 0.0f, 6.0f);
    items.back()->window.name = "cslLive_com_maxfps";
    AddRow(items, gameplay, source, 290, "HORIZONTAL SAFE AREA", "safeArea_horizontal", nullptr, 0.0f, 1.0f);
    AddRow(items, gameplay, source, 312, "VERTICAL SAFE AREA", "safeArea_vertical", nullptr, 0.0f, 1.0f);
    AddRow(items, gameplay, source, 334, "LEGACY WEAPON SWITCHING (HOST)", "pm_legacySwitching",
        "exec \"toggle pm_legacySwitching\" ;");
    itemDef_s *const warning
        = MakeItem(gameplay, source, 360, "UNLIMITED FPS: GOING OVER 333 MAY BREAK PHYSICS", nullptr);
    warning->type = ITEM_TYPE_TEXT;
    warning->window.name = "cslFpsWarning";
    warning->textscale = 0.2f;
    items.push_back(warning);
    AppendItems(gameplay, items);

    if (menuDef_t *const controls = FindMenu("ingame_controls"); controls && !IsExtended(controls))
    {
        // CONTROLLER stands below MULTIPLAYER, above RESET TO DEFAULT.
        for (int32_t i = 46; i < controls->itemCount; ++i)
        {
            controls->items[i]->window.rect.y += 24.0f;
            controls->items[i]->window.rectClient.y += 24.0f;
        }
        items.clear();
        AddButton(items, controls, source, 270, "CONTROLLER", "open ingame_controller ;");
        AppendItems(controls, items);
    }
    MakeControllerPages(gameplay, source);
    MakeGraphicsPages(gameplay, source, FindMenu("ingame"));
}

// ---- the values that the pages show ----

static std::string DvarText(const char *name)
{
    const char *const text = base::Dvar_Text(name);
    return text ? text : "";
}

static std::string GraphicsText(const std::string &key)
{
    std::string text = s_video[key];
    if (key == "r_borderless")
        return text == "1" ? "BORDERLESS FULLSCREEN" : s_video["r_fullscreen"] == "1" ? "FULLSCREEN" : "WINDOWED";
    if (key == "r_vsync" || key == "sm_enable" || key == "fx_marks")
        return text == "1" ? "ENABLED" : "DISABLED";
    if (key == "r_aaSamples" || key == "r_texFilterAnisoMax")
        return text == "1" ? "OFF" : text + "X";
    if (key == "r_rendererPreference")
        return s_video["sf_bx_alt_vid_quality"] == "1" ? "LOW" : text;
    if (key == "r_picmip")
    {
        if (s_video["r_picmip_manual"] == "0")
            return "AUTO";
        static constexpr const char *s_names[] = { "EXTRA", "HIGH", "MEDIUM", "LOW" };
        return text.size() == 1 && text[0] >= '0' && text[0] <= '3' ? s_names[text[0] - '0'] : "CUSTOM";
    }
    if (key == "r_lodScaleParam")
        return text == "0" ? "LOW" : text == "1" ? "MEDIUM" : "HIGH";
    return text;
}

// The field of view goes in steps of 5, the safe areas in steps of 5 %, but only when the slider moved them.
static std::string SliderText(const std::string &key, bool isTopMenu)
{
    const bool isSafeArea = key[0] == 's';
    const float step = isSafeArea ? 0.05f : 5.0f;
    const float current = (float)base::Dvar_Number(key.c_str());
    const float snapped
        = std::clamp(std::round(current / step) * step, isSafeArea ? 0.0f : 65.0f, isSafeArea ? 1.0f : 160.0f);
    const auto previous = s_lastSliderValues.find(key);
    const bool isChanged
        = isTopMenu && previous != s_lastSliderValues.end() && std::abs(previous->second - current) > 0.00001f;
    if (isChanged && std::abs(current - snapped) > 0.00001f)
        base::Dvar_SetText(key.c_str(), std::to_string(snapped).c_str());
    const float shown = isChanged ? snapped : current;
    if (isTopMenu)
        s_lastSliderValues[key] = shown;
    return std::to_string((int32_t)std::round(shown * (isSafeArea ? 100.0f : 1.0f)));
}

static std::string MaxFpsText(bool isTopMenu)
{
    static constexpr const char *SLIDER = "ui_cslFpsSlider";
    if (isTopMenu)
    {
        const int32_t maxFps = (int32_t)base::Dvar_Number("com_maxfps");
        const float slider = (float)base::Dvar_Number(SLIDER);
        const auto previous = s_lastSliderValues.find(SLIDER);
        if (previous == s_lastSliderValues.end())
        {
            int32_t closest = 0;
            for (int32_t i = 1; i < (int32_t)std::size(s_fpsPresets); ++i)
                if (std::abs(s_fpsPresets[i] - maxFps) < std::abs(s_fpsPresets[closest] - maxFps))
                    closest = i;
            base::Dvar_SetText(SLIDER, std::to_string(closest).c_str());
            s_lastSliderValues[SLIDER] = (float)closest;
        }
        else if (std::abs(slider - previous->second) > 0.00001f)
        {
            const int32_t preset = std::clamp((int32_t)std::round(slider), 0, (int32_t)std::size(s_fpsPresets) - 1);
            base::Dvar_SetText(SLIDER, std::to_string(preset).c_str());
            base::Dvar_SetText("com_maxfps", std::to_string(s_fpsPresets[preset]).c_str());
            previous->second = (float)preset;
        }
    }
    const int32_t maxFps = (int32_t)base::Dvar_Number("com_maxfps");
    if (!maxFps)
        return "UNLIMITED";
    return std::to_string(maxFps) + (maxFps == 30 ? " (NATIVE)" : "");
}

static void UpdateControllerPicture(itemDef_s *item)
{
    std::string family = DvarText("ui_controllerIcons");
    if (family != "xbox" && family != "ps3")
        family = DvarText("ui_controllerIconFamily");
    item->window.background = (Material *)DB_FindXAssetHeader(
        ASSET_TYPE_MATERIAL, family == "ps3" ? "ps3_controller_ingame" : "xenon_controller_ingame", false);
    item->window.style = item->window.background ? WINDOW_STYLE_SHADER : WINDOW_STYLE_EMPTY;
}

static void UpdateLiveItem(const menuDef_t *menu, bool isTopMenu, itemDef_s *item)
{
    const std::string key = item->window.name + strlen(LIVE_ITEM_PREFIX);
    std::string text;
    const dvar_s *const dvar = base::Dvar_Find(key.c_str());
    if (!dvar)
        text = "UNAVAILABLE";
    else if (key == "cg_fov" || key.starts_with("safeArea_"))
        text = SliderText(key, isTopMenu);
    else if (HasName(menu->window, "ingame_graphics") && s_video.contains(key))
        text = GraphicsText(key);
    else if (key == "com_maxfps")
        text = MaxFpsText(isTopMenu);
    else if (base::Dvar_TypeOf(dvar) == base::DvarType::Bool)
        text = base::Dvar_Number(key.c_str()) != 0.0 ? "ENABLED" : "DISABLED";
    else
        text = DvarText(key.c_str());
    for (char &c : text)
        c = (char)toupper((uint8_t)c);
    std::array<char, 128> &output = s_liveTexts[key];
    snprintf(output.data(), output.size(), "%s", text.c_str());
    item->text = output.data();
}

void UI_UpdateIngameSettings()
{
    if (!DB_UsesConsolation())
        return;
    ExtendMenus();
    const int32_t openCount = uiContext.openMenuCount;
    const menuDef_t *const top = openCount ? uiContext.menuStack[openCount - 1] : nullptr;
    if (top != s_lastTopMenu)
    {
        s_lastSliderValues.clear();
        s_lastTopMenu = top;
    }
    for (int32_t i = 0; i < openCount; ++i)
    {
        const menuDef_t *const menu = uiContext.menuStack[i];
        for (int32_t j = 0; j < menu->itemCount; ++j)
        {
            itemDef_s *const item = menu->items[j];
            if (HasName(item->window, "cslControllerPicture"))
                UpdateControllerPicture(item);
            else if (HasName(item->window, "cslFpsWarning"))
                item->window.dynamicFlags[0] = base::Dvar_Number("com_maxfps") == 0.0 ? WINDOW_VISIBLE : 0;
            else if (item->window.name && !strncmp(item->window.name, LIVE_ITEM_PREFIX, strlen(LIVE_ITEM_PREFIX)))
                UpdateLiveItem(menu, menu == top, item);
        }
    }
}

// ---- cslIngameVideo ----

static void BeginVideo()
{
    s_video.clear();
    for (const char *const name : s_videoDvars)
        if (base::Dvar_Find(name))
            s_video[name] = DvarText(name);
    s_originalVideo = s_video;
}

static void CycleVideo(const char *key, std::initializer_list<const char *> choices)
{
    const auto entry = s_video.find(key);
    if (entry == s_video.end())
        return;
    auto choice = std::find(choices.begin(), choices.end(), entry->second);
    if (choice != choices.end())
        ++choice;
    entry->second = choice == choices.end() ? *choices.begin() : *choice;
}

static void CycleVideoEnum(const char *key)
{
    const dvar_s *const dvar = base::Dvar_Find(key);
    const int32_t count = dvar ? base::Dvar_EnumCount(dvar) : 0;
    if (count <= 0 || !s_video.contains(key))
        return;
    int32_t index = 0;
    while (index < count && s_video[key] != base::Dvar_EnumName(dvar, index))
        ++index;
    s_video[key] = base::Dvar_EnumName(dvar, (index + 1) % count);
}

// LOW is the first renderer with the other quality, MEDIUM and HIGH are the renderers.
static void CycleVideoQuality()
{
    const dvar_s *const dvar = base::Dvar_Find("r_rendererPreference");
    const int32_t count = dvar ? base::Dvar_EnumCount(dvar) : 0;
    if (count <= 0)
        return;
    std::string &renderer = s_video["r_rendererPreference"], &isLow = s_video["sf_bx_alt_vid_quality"];
    if (isLow == "1")
        isLow = "0";
    else if (renderer == base::Dvar_EnumName(dvar, count - 1))
    {
        renderer = base::Dvar_EnumName(dvar, 0);
        isLow = "1";
    }
    else
        CycleVideoEnum("r_rendererPreference");
    if (isLow == "1" || renderer == base::Dvar_EnumName(dvar, 0))
        s_video["sm_enable"] = "0";
}

// AUTO, LOW, MEDIUM, HIGH and EXTRA as the stock menu sets them.
static void CycleVideoTextures()
{
    static constexpr const char *s_keys[] = { "r_picmip_manual", "r_picmip", "r_picmip_bump", "r_picmip_spec" };
    static constexpr const char *s_presets[][4]
        = { { "0", "0", "0", "0" }, { "1", "3", "2", "2" }, { "1", "2", "1", "1" }, { "1", "1", "0", "0" }, { "1", "0", "0", "0" } };
    size_t index = 0;
    for (; index < std::size(s_presets); ++index)
        if (std::equal(std::begin(s_keys), std::end(s_keys), s_presets[index],
                [](const char *key, const char *value) { return s_video[key] == value; }))
            break;
    index = (index + 1) % std::size(s_presets);
    for (size_t i = 0; i < std::size(s_keys); ++i)
        s_video[s_keys[i]] = s_presets[index][i];
}

static void CycleVideoDisplay()
{
    std::string &borderless = s_video["r_borderless"], &fullscreen = s_video["r_fullscreen"];
    const char *newBorderless = "0", *newFullscreen = "0";
    if (borderless != "1")
        (fullscreen == "1" ? newBorderless : newFullscreen) = "1";
    borderless = newBorderless;
    fullscreen = newFullscreen;
}

static void ApplyVideo()
{
    for (const auto &[key, value] : s_video)
        if (s_originalVideo.contains(key) && s_originalVideo[key] != value)
            base::Dvar_SetText(key.c_str(), value.c_str());
    s_originalVideo = s_video;
    Menus_CloseByName(&uiContext, "ingame_graphics");
    base::Command_AddText("vid_restart\n");
}

static void IngameVideo_f()
{
    if (base::Command_ArgCount() < 2 || !FindMenu("ingame_graphics"))
        return;
    const std::string action = base::Command_Arg(1);
    if (action == "begin")
        BeginVideo();
    else if (action == "exit" && s_video != s_originalVideo)
        Menus_OpenByName(&uiContext, "ingame_video_discard");
    else if (action == "exit")
        Menus_CloseByName(&uiContext, "ingame_graphics");
    else if (action == "discard")
    {
        s_video = s_originalVideo;
        Menus_CloseByName(&uiContext, "ingame_video_discard");
        Menus_CloseByName(&uiContext, "ingame_graphics");
    }
    else if (action == "apply")
        ApplyVideo();
    else if (action == "mode")
        CycleVideoEnum("r_mode");
    else if (action == "quality")
        CycleVideoQuality();
    else if (action == "display")
        CycleVideoDisplay();
    else if (action == "aa")
        CycleVideo("r_aaSamples", { "1", "2", "4", "8", "16" });
    else if (action == "aniso")
    {
        CycleVideo("r_texFilterAnisoMax", { "1", "2", "4", "8", "16" });
        s_video["r_texFilterAnisoMin"] = s_video["r_texFilterAnisoMax"];
    }
    else if (action == "vsync")
        CycleVideo("r_vsync", { "0", "1" });
    else if (action == "shadows")
        CycleVideo("sm_enable", { "0", "1" });
    else if (action == "lights")
        CycleVideo("r_dlightLimit", { "0", "1", "2", "3", "4" });
    else if (action == "models")
        CycleVideo("r_lodScaleParam", { "0", "1", "2" });
    else if (action == "marks")
        CycleVideo("fx_marks", { "0", "1" });
    else if (action == "textures")
        CycleVideoTextures();
    else if (action == "position")
        s_video["vid_xpos"] = s_video["vid_ypos"] = "0";
    else
        base::PrintWarning(0, "cslIngameVideo: unknown menu action '%s'\n", action.c_str());
}

void UI_AddIngameSettingsCommands()
{
    base::DvarDef slider;
    slider.name = "ui_cslFpsSlider";
    slider.type = base::DvarType::Float;
    slider.reset.vector[0] = 2.0f;
    slider.floatMax = 6.0f;
    slider.description = "In-game FPS preset slider index (menu transport only).";
    base::Dvar_Register(slider);
    base::Command_Add("cslIngameVideo", IngameVideo_f);
}

} // namespace qos
