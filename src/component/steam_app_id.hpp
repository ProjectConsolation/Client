#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>

namespace steam_matchmaking
{
	// Steam app IDs have 24 bits. Zero and the 64-bit IDs of non-Steam shortcuts are not app IDs.
	inline bool is_app_id(std::string_view text)
	{
		while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
		while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n'))
			text.remove_suffix(1);
		std::uint64_t id = 0;
		const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), id);
		return error == std::errc{} && end == text.data() + text.size() && id != 0 && id < (1u << 24);
	}

	// Returns the ID to put in SteamAppId, or an empty string to leave the environment alone.
	// Steam starts non-Steam shortcuts (as on a Steam Deck) with SteamAppId=0, which would
	// otherwise win over steam_appid.txt and the default.
	inline std::string select_app_id(const std::string& app_id, const std::string& game_id,
		const bool has_file, const std::string& file_id, const std::uint32_t default_id)
	{
		if (is_app_id(app_id) || (app_id.empty() && is_app_id(game_id))) return {};
		if (has_file)
		{
			// Without the variable, the SDK reads the file itself.
			if (app_id.empty()) return {};
			if (is_app_id(file_id)) return std::to_string(std::stoul(file_id));
		}
		return std::to_string(default_id);
	}
}
