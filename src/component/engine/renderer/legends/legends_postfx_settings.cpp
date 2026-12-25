#include <std_include.hpp>
#include "game/game.hpp"
#include "legends_postfx_settings.hpp"

namespace legends_postfx
{
	namespace
	{
		void copy_settings(game::XAssetHeader header, void* data) noexcept
		{
			const auto* file = header.rawfile;
			if (file && file->name)
				static_cast<bloom_rawfile_copy*>(data)->observe(file->name, file->len, file->buffer);
		}
	}
	bloom_settings_result load_bundled_bloom(const std::string_view current_map)
	{
		// Experimental namespace is intentionally scoped to the generated test;
		// retail maps/frontends never make this lookup or consume these settings.
		if (current_map != "mp_icehotel_bundletest") return {bloom_settings_status::unsupported_map, {}};
		const auto name = "consolation/legends/" + std::string(current_map) + "/bloom.json";
		std::vector<char> storage(1024 * 1024 + 1);
		bloom_rawfile_copy copied{name, storage};
		// QoS 103DFCA0 copies with native DB read ownership; no returned RawFile
		// pointer can become stale between lookup unlock and copying/parsing.
		game::DB_EnumXAssets_FastFile(game::ASSET_TYPE_RAWFILE, copy_settings, &copied, false);
		if (!copied.seen) return {bloom_settings_status::missing, {}};
		if (copied.invalid) return {bloom_settings_status::invalid, {}};
		try
		{
			auto parsed = parse_bundled_bloom(current_map, {storage.data(), copied.length});
			if (!parsed) return {bloom_settings_status::invalid, {}};
			return {bloom_settings_status::ready, std::move(parsed)};
		}
		catch (...) { return {bloom_settings_status::invalid, {}}; }
	}
}
