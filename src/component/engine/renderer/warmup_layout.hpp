#pragma once
#include <cstring>
#include <type_traits>

namespace warmup_layout
{
    // QoS PC common_mp/warmup: the script timer is CENTER + (0,160).
    // Its menu label was baseline-anchored at TOP + 415, while the rules
    // were FULLSCREEN + 416/445. Keep the native timer and move only this
    // verified presentation into a shared screen-centred countdown row.
    template <typename Menu> bool apply(Menu* menu)
    {
        if (!menu || !menu->window.name || std::strcmp(menu->window.name, "warmup")
            || !menu->items || menu->itemCount <= 0 || menu->itemCount > 512) return false;
        using Item = decltype(menu->items[0]);
        // Remove the reference from the pointer-array subscript expression.
        using Pointer = std::remove_reference_t<Item>;
        Pointer label = nullptr, upper = nullptr, lower = nullptr;
        for (int i = 0; i < menu->itemCount; ++i)
        {
            auto* item = menu->items[i];
            if (!item) continue;
            const auto& r = item->window.rectClient;
            if (item->text && !std::strcmp(item->text, "@MPUI_MATCH_STARTS_IN_COLON"))
            {
                if (label) return false;
                label = item;
            }
            if (r.x == -82 && r.w == 854 && r.horzAlign == 4 && r.vertAlign == 4)
            {
                if (r.y == 416 && r.h == 2) { if (upper) return false; upper = item; }
                if (r.y == 445 && r.h == 1) { if (lower) return false; lower = item; }
            }
        }
        if (!label || !upper || !lower) return false;
        const auto& r = label->window.rectClient;
        if (r.x != 66 || r.y != 415 || r.w != 128 || r.h != 24
            || r.horzAlign != 0 || r.vertAlign != 1 || label->textAlignMode != 0
            || label->rectYExp.numEntries || upper->rectYExp.numEntries
            || lower->rectYExp.numEntries) return false;
        label->window.rect = label->window.rectClient = {66, 146, 220, 28, 0, 2};
        label->textAlignMode = 8; // vertically centred, left aligned
        label->textaligny = 0;
        for (auto& cached : label->textRect) cached = {}; // native extent cache
        upper->window.rect.y = upper->window.rectClient.y = 386;
        lower->window.rect.y = lower->window.rectClient.y = 415;
        return true;
    }
}
