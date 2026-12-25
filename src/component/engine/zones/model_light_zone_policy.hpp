#pragma once
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace fastfiles::model_light
{
    // Explicit v41 Ice Hotel probe, NOT a generic model-lighting replacement.
    // Its scaled positional grid requires the paired decode shaders. Remove
    // this name gate when converted zones carry a validated lighting contract.
    inline constexpr std::string_view map_name = "mp_icehotel_lightgridtest";
    inline constexpr std::string_view companion_name = "mp_icehotel_lightgridtest_modellight";
    inline constexpr std::string_view bundled_map_name = "mp_icehotel_bundletest";
    inline constexpr int map_flags = 2;
    inline constexpr int companion_flags = 0x12;
    inline constexpr std::size_t max_batch = 8;

    inline bool same_name(const char* name, const std::string_view wanted)
    {
        if (!name) return false;
        const std::string_view text(name);
        if (text.size() != wanted.size()) return false;
        for (std::size_t i = 0; i < text.size(); ++i)
        {
            const auto ch = text[i] >= 'A' && text[i] <= 'Z' ? text[i] + ('a' - 'A') : text[i];
            if (ch != wanted[i]) return false;
        }
        return true;
    }

    // v43 owns both uniquely named techsets and original-name material roots.
    // Native 103DF350 preserves canonical material pointers; 103E0390 restores
    // their104-byte headers on unload. Priority18 beats common17, while bit2
    // retains ordinary next-map/frontend retirement. No companion is injected.
    // Experimental name gate: remove after a validated zone lighting contract.
    template <typename Zone, typename Exists>
    std::vector<Zone> bundled_batch(const std::span<const Zone> input, Exists exists)
    {
        std::size_t index = input.size();
        bool paired = false;
        for (std::size_t i = 0; i < input.size(); ++i)
        {
            paired |= same_name(input[i].name, map_name) || same_name(input[i].name, companion_name);
            if (!same_name(input[i].name, bundled_map_name)) continue;
            if (index != input.size()) throw std::runtime_error("duplicate bundled lighting map");
            index = i;
        }
        if (index == input.size()) return {};
        if (paired) throw std::runtime_error("bundled and paired lighting probes cannot share a batch");
        if (input.size() > max_batch) throw std::runtime_error("bundled lighting batch exceeds verified bound");
        if (input[index].allocFlags != map_flags || input[index].freeFlags != map_flags)
            throw std::runtime_error("bundled lighting map requires native alloc/free=2 transition");
        if (!exists(bundled_map_name)) throw std::runtime_error("bundled lighting map is missing");
        std::vector<Zone> result(input.begin(), input.end());
        result[index].allocFlags = companion_flags;
        return result;
    }

    // QoS PC 1.1: 103E1CF0 frees ALL requested classes before queueing;
    // 103E0640 compares integer priorities (18 overrides common's 17).
    // 103F7530 returns to ui_mp with freeFlags=14, retiring flags 18 via bit2.
    // Preserve native ownership, rather than loading global/resident shaders.
    // KisakCOD DB_LoadXAssets/DB_OverrideAsset corroborate the architecture;
    // these flag values and call sites are verified against QoS, not copied.
    template <typename Zone, typename Exists>
    std::vector<Zone> paired_batch(const std::span<const Zone> input, Exists exists)
    {
        std::size_t map_index = input.size(), companion_index = input.size();
        for (std::size_t i = 0; i < input.size(); ++i)
        {
            if (same_name(input[i].name, map_name))
            {
                if (map_index != input.size()) throw std::runtime_error("duplicate model-light probe map");
                map_index = i;
            }
            if (same_name(input[i].name, companion_name))
            {
                if (companion_index != input.size()) throw std::runtime_error("duplicate model-light companion");
                companion_index = i;
            }
        }
        if (map_index == input.size())
        {
            if (companion_index != input.size())
                throw std::runtime_error("model-light companion cannot load without its paired map");
            return {}; // Stock/frontend/load-screen batches are untouched.
        }
        const auto& map = input[map_index];
        if (map.allocFlags != map_flags || map.freeFlags != map_flags)
            throw std::runtime_error("model-light probe requires the native map transition (alloc/free=2)");
        if (!exists(map_name) || !exists(companion_name))
            throw std::runtime_error("model-light probe map/companion pair is incomplete");
        if (input.size() + (companion_index == input.size() ? 1 : 0) > max_batch)
            throw std::runtime_error("model-light expansion exceeds verified pending-zone batch bound");
        if (companion_index != input.size())
        {
            const auto& companion = input[companion_index];
            if (companion_index >= map_index || companion.allocFlags != companion_flags || companion.freeFlags != 0)
                throw std::runtime_error("model-light companion must precede its map with alloc=18/free=0");
            return {input.begin(), input.end()};
        }
        std::vector<Zone> result;
        result.reserve(input.size() + 1);
        for (std::size_t i = 0; i < input.size(); ++i)
        {
            // This literal's static lifetime outlives the native queue copy.
            if (i == map_index) result.push_back({companion_name.data(), companion_flags, 0});
            result.push_back(input[i]);
        }
        return result;
    }
}
