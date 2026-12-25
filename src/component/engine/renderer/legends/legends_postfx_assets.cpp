#include <std_include.hpp>
#include "game/game.hpp"
#include "legends_postfx_assets.hpp"
#include "legends_postfx_quad.hpp"

namespace legends_postfx
{
	namespace
	{
		struct material_scan { bloom_material_collector collector; bool valid{true}; };
		void collect_material(game::XAssetHeader header, void* data) noexcept
		{
			if (!header.material || !header.material->name) return;
			auto& scan = *static_cast<material_scan*>(data);
			const auto role = scan.collector.role_for(header.material->name);
			if (!role || !scan.valid) return;
			scan.collector.observe(header.material->name, header.material);
			// Graphs are inspected while DB read ownership still covers all of
			// their dependencies. This validator allocates nothing/calls no engine
			// functions; contain any future C++ exception inside the callback.
			try
			{
				const std::array<std::uint32_t, 2> inputs{*role == static_cast<unsigned>(bloom_role::extract) ? 12u : 10u, 12u};
				const auto count = *role == static_cast<unsigned>(bloom_role::blend) ? 2u : 1u;
				scan.valid = native::valid_bloom_material_inputs(header.material, std::span(inputs).first(count));
			}
			catch (...) { scan.valid = false; }
		}
	}

	bloom_assets_result load_bundled_bloom_assets(const std::string_view current_map)
	{
		auto settings = load_bundled_bloom(current_map);
		switch (settings.status)
		{
		case bloom_settings_status::unsupported_map: return {bloom_assets_status::unsupported_map, {}};
		case bloom_settings_status::missing: return {bloom_assets_status::missing_settings, {}};
		case bloom_settings_status::invalid: return {bloom_assets_status::invalid_settings, {}};
		case bloom_settings_status::ready: break;
		}
		if (!settings.value) return {bloom_assets_status::invalid_settings, {}};
		material_scan scan{bloom_material_collector(current_map)};
		// QoS 103DFCA0 cdecl(type, callback(header, userdata), userdata, overrides):
		// native read lock, 0x9C40 BYTES of ushort hash buckets, 16-byte entries.
		// false visits canonical resident headers, not overridden donor graphs.
		// Comparative source: KisakCOD DB_EnumXAssets_FastFile. Do not replace
		// with the manual pool walker or DB_FindXAssetHeader's default path.
		game::DB_EnumXAssets_FastFile(game::ASSET_TYPE_MATERIAL, collect_material, &scan, false);
		if (!scan.valid || !scan.collector.valid()) return {bloom_assets_status::invalid_materials, {}};
		const auto materials = scan.collector.complete();
		if (!materials) return {bloom_assets_status::missing_materials, {}};
		return {bloom_assets_status::ready, bundled_bloom_assets{std::move(*settings.value), *materials}};
	}
}
