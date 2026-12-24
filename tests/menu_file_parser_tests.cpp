#define CONSOLATION_MENU_PARSER_TEST
namespace console
{
    template <typename... Args> void warn(const char*, Args...) {}
}
#include "../src/component/engine/scripting/menu_file.cpp"
#include <iostream>
#include <iterator>

int main(int argc, char** argv)
{
    if (argc != 6) return 2;
    std::ifstream file(argv[1]);
    if (!file) return 3;
    const std::string source((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const auto menus = menu_file::parse_menu_file(source);
    if (menus.size() != 1 || menus[0].items.size() != 2
        || menus[0].on_esc.find("close disk_menu_test ;") == std::string::npos
        || menus[0].items[1].action.find("close disk_menu_test ;") == std::string::npos) return 4;
    const auto quoted = menu_file::parse_menu_file(
        "menuDef { name test onEsc { exec \"echo }\"; /* } */ // }\n close test; } }");
    if (quoted.size() != 1 || quoted[0].on_esc.find("close test ;") == std::string::npos
        || quoted[0].on_esc.find('\n') != std::string::npos
        || quoted[0].on_esc.find("/*") != std::string::npos) return 5;
    const auto script = menu_file::normalize_script("\n exec \"echo a;b // not comment\";\n// ignore\n close self;\n");
    if (script.find('\n') != std::string::npos || script.find("ignore") != std::string::npos
        || script.find("\"echo a;b // not comment\" ;") == std::string::npos
        || script.find("close self ;") == std::string::npos) return 24;
    for (std::size_t slide = 0; slide < 4; ++slide)
    {
        const auto uv = menu_slideshow::cover(1, 2, slide, .5f);
        if (uv.s0 < 0 || uv.t0 < 0 || uv.s1 > 1 || uv.t1 > 1
            || std::abs((uv.s1 - uv.s0) / (uv.t1 - uv.t0) - 2) > .001f) return 25;
        const auto first = menu_slideshow::cover(1, 2, slide, 0);
        const auto last = menu_slideshow::cover(1, 2, slide, 1);
        if (!(first.s0 > last.s0) || first.t0 != last.t0 || first.t1 != last.t1) return 28;
    }
    const auto before = menu_slideshow::sample(7999, 4);
    const auto after = menu_slideshow::sample(8000, 4);
    if (before.current != after.previous || before.alpha != 1 || after.alpha != 0
        || std::abs(before.progress - after.previous_progress) > .001f) return 26;
    if (menu_slideshow::sample(750, 4).alpha != .5f) return 27;
    if (menu_slideshow::background_progress(0) != 0
        || menu_slideshow::background_progress(30000) != .5f
        || menu_slideshow::background_progress(60000) != 1
        || menu_slideshow::background_progress(90000) != .5f
        || menu_slideshow::background_progress(120000) != 0) return 36;
    const auto visibility = menu_file::parse_menu_file(
        "menuDef { name test visible 1 itemDef { name hidden visible 0 } itemDef { name shown visible 1 } }");
    if (!visibility[0].visible || visibility[0].items[0].visible || !visibility[0].items[1].visible) return 7;
    if (menus[0].visible || !menus[0].items[0].visible) return 8;
    const auto overlay = menu_file::parse_menu_file(
        "menuDef { name logo overlayFor main scaleformMenu mpmainmenu visible 1 fullscreen 0 "
        "itemDef { name image rect -335 72 312 104 3 1 style WINDOW_STYLE_SHADER "
        "background logo_csl.png forecolor 1 1 1 1 decoration } }");
    if (overlay[0].overlay_for != "main" || overlay[0].scaleform_menu != "mpmainmenu"
        || overlay[0].items[0].background != "logo_csl.png" || !overlay[0].items[0].decoration) return 9;
    std::ifstream logo_file(argv[2]);
    if (!logo_file) return 10;
    const auto logo = menu_file::parse_menu_file(std::string(
        (std::istreambuf_iterator<char>(logo_file)), std::istreambuf_iterator<char>()));
    if (logo.size() != 1 || logo[0].items.size() != 1 || logo[0].overlay_for != "main"
        || !logo[0].visible || logo[0].items[0].rect.w / logo[0].items[0].rect.h != 3.0f) return 11;
    std::ifstream main_file(argv[3]);
    if (!main_file) return 13;
    const auto frontend = menu_file::parse_menu_file(std::string(
        (std::istreambuf_iterator<char>(main_file)), std::istreambuf_iterator<char>()));
    if (frontend.size() != 2 || frontend[0].name != "csl_main"
        || frontend[0].full_screen != 1 || !frontend[0].background.empty()) return 14;
    int buttons = 0;
    for (const auto& item : frontend[0].items)
    {
        if (item.type == 1)
        {
            ++buttons;
            if (item.decoration || item.action.empty() || item.on_focus.empty() || item.leave_focus.empty()) return 15;
        }
        else if (!item.decoration) return 16;
        if (item.name == "logo" && (item.background != "logo_csl.png"
            || std::abs(item.rect.w / item.rect.h - 3.0f) > 0.001f
            || item.fore_color[3] != 0.65f || item.rect.horz_align != 3
            || item.rect.x != -183 || item.rect.y != 205)) return 17;
        if (item.name == "video_tint" && (!item.background.empty() || item.style != 1
            || item.back_color[3] != 0.35f || item.rect.horz_align != 0)) return 22;
        if (item.name == "preview_online" || item.name == "preview_local")
        {
            const auto name = item.name == "preview_online" ? "card_online" : "card_local";
            const auto card = std::find_if(frontend[0].items.begin(), frontend[0].items.end(),
                [name](const auto& candidate) { return candidate.name == name; });
            if (card == frontend[0].items.end() || item.rect.x <= card->rect.x || item.rect.y <= card->rect.y
                || item.rect.x + item.rect.w >= card->rect.x + card->rect.w
                || item.rect.y + item.rect.h >= card->rect.y + card->rect.h) return 32;
        }
    }
    if (buttons != 7) return 18;
    const auto font_modes = menu_file::parse_menu_file(
        "menuDef { name fonts itemDef { name big font bigfont } itemDef { name console font consolefont } "
        "itemDef { name objective font objectivefont } itemDef { name bold font boldfont } }");
    if (font_modes[0].items[0].font_enum != 2 || font_modes[0].items[1].font_enum != 5
        || font_modes[0].items[2].font_enum != 6 || font_modes[0].items[3].font_enum != 4) return 23;
    for (int i = 0; i < 5; ++i)
    {
        const auto found = std::find_if(frontend[0].items.begin(), frontend[0].items.end(),
            [i](const auto& item) { return item.type == 1 && item.rect.x == 32 + i * 115 && item.rect.y == 78; });
        if (found == frontend[0].items.end()) return 21;
    }
    for (std::size_t i = 1; i < frontend.size(); ++i)
        if (frontend[i].on_esc.empty() || frontend[i].on_open.empty() || frontend[i].full_screen) return 19;
    std::ifstream lobby_file(argv[4]);
    if (!lobby_file) return 29;
    const auto lobbies = menu_file::parse_menu_file(std::string(
        (std::istreambuf_iterator<char>(lobby_file)), std::istreambuf_iterator<char>()));
    if (lobbies.size() != 7) return 30;
    for (const auto& lobby : lobbies)
    {
        if (lobby.on_esc.empty() || lobby.on_open.empty() || !lobby.full_screen) return 31;
        for (const auto& item : lobby.items)
        {
            if (item.type == 1 && (item.action.find("play \"ui_pause_select\"") == std::string::npos
                || item.on_focus.find("play \"ui_pause_updown\"") == std::string::npos)) return 42;
            if (item.rect.horz_align == 1 && (item.rect.x < 0 || item.rect.y < 0
                || item.rect.x + item.rect.w > 640 || item.rect.y + item.rect.h > 480)) return 37;
            if (item.name == "settings" && item.rect.y == 78 && item.text_align_y != 18) return 38;
            if (item.name == "player_heading" && item.text != "PLAYERS IN LOBBY") return 39;
            if (item.name == "players" && (item.lb_feeder != 25 || item.border != 1)) return 40;
            if (item.name == "choices" && (item.lb_feeder != (lobby.name == "csl_maps" ? 1 : 29)
                || !item.action.empty() || item.key_actions.size() != 2
                || item.key_actions[0].first != 13 || item.key_actions[1].first != 191
                || item.key_actions[0].second.find("close " + lobby.name) == std::string::npos)) return 41;
        }
        if (lobby.on_esc.find("play \"ui_pause_back\"") == std::string::npos) return 43;
    }
    std::ifstream browser_file(argv[5]);
    if (!browser_file) return 33;
    const auto browsers = menu_file::parse_menu_file(std::string(
        (std::istreambuf_iterator<char>(browser_file)), std::istreambuf_iterator<char>()));
    if (browsers.size() != 1 || browsers[0].name != "csl_serverbrowser"
        || browsers[0].on_esc.find("cslMenuRoute browserback") == std::string::npos) return 34;
    const auto rows = std::find_if(browsers[0].items.begin(), browsers[0].items.end(),
        [](const auto& item) { return item.name == "servers"; });
    if (rows == browsers[0].items.end() || rows->type != 6 || rows->lb_feeder != 2
        || rows->lb_columns.size() != 5 || rows->lb_columns[4][0] != 517
        || rows->lb_double_click.find("JoinServer") == std::string::npos
        || !rows->action.empty() || rows->key_actions.size() != 2
        || rows->key_actions[0].second.find("JoinServer") == std::string::npos
        || rows->lb_select_border[0] != .85f) return 35;
    const auto wrapped = menu_file::parse_menu_file("{" + source + "}");
    if (wrapped.size() != menus.size() || wrapped[0].name != menus[0].name) return 20;
    if (menu_file::unsupported_directive_line(source) != 0
        || menu_file::unsupported_directive_line("// #ignored\n/* #ignored */\nmenuDef { name \"#quoted\" }") != 0
        || menu_file::unsupported_directive_line("// ignored\n#include \"ui/menudef.h\"") != 2
        || menu_file::unsupported_directive_line("menuDef { onOpen { #include test } }") != 1
        || menu_file::unsupported_directive_line("\"escaped \\\" #quoted\"\n#define TEST 1") != 2) return 12;
    const std::vector<std::string> invalid{
        "{" + source,
        "{" + source + "}}",
        "{{" + source + "}}",
        "#include \"missing.inc\"\n" + source,
        "menuDef { name test onEsc { close test; }",
        "menuDef { name test /* unfinished",
        "menuDef { name test fullscreen 1e30 }",
        "menuDef { name test fullscreen 0.5 }",
        "menuDef { name test unknownField 1 }",
        "menuDef { name test visible 2 }",
        "menuDef { name test visible { 1 } }",
        "menuDef { name test itemDef { name test visible -1 } }",
        "menuDef { name test itemDef { name test visible 0.5 } }",
        "menuDef { name test itemDef { name test disabled { 1 } } }",
        "menuDef { name test itemDef { type 6 columns -1 } }",
        "menuDef { name test itemDef { execKeyInt -1 { close test; } } }",
        "menuDef { name test itemDef { execKeyInt 256 { close test; } } }",
        "menuDef { name test itemDef { type 6 columns 17 } }",
        "menuDef { name test itemDef { type 6 columns 1 0 20 5 } }",
        "menuDef { name test overlayFor main fullscreen 1 }",
        "menuDef { name test overlayFor main onOpen { exec test; } }",
        "menuDef { name test scaleformMenu mpmainmenu }",
        "menuDef { name test overlayFor main itemDef { background test.png rect 1 1 2 2 1 1 } }",
        "menuDef { name test overlayFor main itemDef { decoration background test.png rect 1 1 2 2 1 1 action { exec test; } } }",
        "menuDef { name test overlayFor main itemDef { decoration background test.png rect 1 1 2 2 0 0 } }"
    };
    for (const auto& text : invalid)
    {
        bool rejected = false;
        try { menu_file::parse_menu_file(text); }
        catch (const std::runtime_error&) { rejected = true; }
        if (!rejected) return 6;
    }
    std::cout << "Menu parser: horizontal frontend (2 menus, 7 buttons, 5 tabs), native 5-column browser, 7 lobby/navigation menus, map/mode feeds, framed players, aligned tabs, bounded layouts, rightward crops, two-minute background loop, roots, logo, diagnostic file, quoted/commented braces, visibility, and "
        << invalid.size() << " rejection cases passed\n";
}
