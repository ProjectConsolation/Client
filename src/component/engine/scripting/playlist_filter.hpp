#pragma once
#include <algorithm>
#include <string>
#include <string_view>

namespace playlist_filter
{
	// Drops the "map,mode,weight" lines of maps the player does not have. A playlist
	// that loses all of its entries is removed, so it cannot be picked at all.
	template <typename Available>
	std::string keep_available(const std::string_view data, Available&& available)
	{
		std::string result, block;
		int kept = 0, dropped = 0;
		const auto flush = [&]
		{
			if (kept || !dropped) result += block;
			block.clear();
			kept = dropped = 0;
		};

		for (std::size_t at = 0; at < data.size();)
		{
			const auto end = std::min(data.find('\n', at), data.size() - 1) + 1;
			const auto line = data.substr(at, end - at);
			at = end;
			const auto word = line.substr(0, line.find_first_of(" \t\r\n,"));
			if (word == "playlist" || word == "gametype") flush();
			if (word.starts_with("mp_") && line.substr(word.size()).starts_with(','))
			{
				if (!available(std::string(word))) { ++dropped; continue; }
				++kept;
			}
			block += line;
		}
		flush();
		return result;
	}
}
