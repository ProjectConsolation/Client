#pragma once
#include "legends_postfx_settings.hpp"
#include "legends_postfx_execute.hpp"

namespace legends_postfx
{
	// Prepared before entering the native DB read lock. observe() allocates
	// nothing, invokes no engine functions and cannot unwind through that lock.
	class bloom_material_collector
	{
	public:
		explicit bloom_material_collector(std::string_view map)
		{
			valid_ = settings_detail::map_name(map);
			if (!valid_) return;
			constexpr std::array<std::string_view, 6> roles{"downscale", "extract", "compact", "horizontal", "vertical", "blend"};
			for (unsigned i = 0; i < roles.size(); ++i)
				names_[i] = "consolation/legends/" + std::string(map) + "/bloom_" + std::string(roles[i]);
		}
		void observe(std::string_view name, const void* material) noexcept
		{
			if (!valid_) return;
			for (unsigned i = 0; i < names_.size(); ++i)
			{
				if (name != names_[i]) continue;
				if (!material || seen_[i]) { valid_ = false; return; }
				seen_[i] = true;
				materials_.roles[i] = material;
				return;
			}
		}
		std::optional<unsigned> role_for(std::string_view name) const noexcept
		{
			if (valid_) for (unsigned i = 0; i < names_.size(); ++i) if (name == names_[i]) return i;
			return {};
		}
		bool valid() const noexcept { return valid_; }
		std::optional<bloom_materials> complete() const noexcept
		{
			if (!valid_ || !std::all_of(seen_.begin(), seen_.end(), [](bool value) { return value; })) return {};
			return materials_;
		}
	private:
		std::array<std::string, 6> names_;
		std::array<bool, 6> seen_{};
		bloom_materials materials_;
		bool valid_{};
	};

	struct bundled_bloom_assets
	{
		bundled_bloom_settings settings;
		bloom_materials materials;
	};
	enum class bloom_assets_status { unsupported_map, missing_settings, invalid_settings, missing_materials, invalid_materials, ready };
	struct bloom_assets_result
	{
		bloom_assets_status status;
		std::optional<bundled_bloom_assets> value;
	};
	// Map-load reader. Settings are owned; materials and their entire graphs
	// remain BORROWED DB assets. The map lifecycle owner guards publication by
	// generation and revokes on native unload/override. Any future render consumer
	// must also hold native DB read ownership: this result is not a pin or lease.
	// Never call from rendering or a DB enumeration callback.
	bloom_assets_result load_bundled_bloom_assets(std::string_view current_map);
}
