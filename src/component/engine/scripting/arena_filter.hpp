#pragma once
#include <cctype>
#include <string>
#include <string_view>

namespace arena_filter
{
	// Keeps the { ... } entries of an .arena list whose "map" value passes the check.
	// Text outside entries, unfinished entries and entries without a map are dropped.
	template <typename Installed>
	std::string keep_installed(const std::string_view data, Installed&& installed)
	{
		std::string result, map, key;
		std::size_t begin = std::string_view::npos;
		bool have_key = false;
		std::size_t at = 0;
		while (at < data.size())
		{
			const auto ch = data[at];
			if (std::isspace(static_cast<unsigned char>(ch))) { ++at; continue; }
			if (data.substr(at, 2) == "//")
			{
				at = data.find('\n', at);
				if (at == std::string_view::npos) break;
				continue;
			}
			if (ch == '{')
			{
				begin = at++;
				map.clear();
				have_key = false;
				continue;
			}
			if (ch == '}')
			{
				++at;
				if (begin != std::string_view::npos && !map.empty() && installed(map))
				{
					result.append(data.substr(begin, at - begin));
					result += "\n\n";
				}
				begin = std::string_view::npos;
				continue;
			}

			std::string_view token;
			if (ch == '"')
			{
				const auto end = data.find('"', at + 1);
				if (end == std::string_view::npos) break;
				token = data.substr(at + 1, end - at - 1);
				at = end + 1;
			}
			else
			{
				const auto start = at;
				while (at < data.size() && !std::isspace(static_cast<unsigned char>(data[at]))
					&& data[at] != '"' && data[at] != '{' && data[at] != '}') ++at;
				token = data.substr(start, at - start);
			}
			if (begin == std::string_view::npos) continue;
			if (!have_key) key = token;
			else if (key == "map") map = token;
			have_key = !have_key;
		}
		return result;
	}
}
