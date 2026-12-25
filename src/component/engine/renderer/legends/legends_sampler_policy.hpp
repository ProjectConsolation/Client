#pragma once

#include <string_view>
#include <array>
#include <cstdint>

namespace legends_lighting
{
	// Converter/runtime contract. Only explicitly tagged GI, diffuse and cube
	// reflection images opt in; normal, UI and retail images retain native policy.
	constexpr bool tagged_resource(const std::string_view name, const std::string_view prefix)
	{
		if (!name.starts_with(prefix) || name.size() != prefix.size() + 8) return false;
		for (const auto c : name.substr(prefix.size()))
		{
			if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
		}
		return true;
	}

	constexpr bool is_srgb_gi_image(const std::string_view name)
	{
		return tagged_resource(name, "consolation/legends/gi_srgb/");
	}

	constexpr bool is_srgb_legends_image(const std::string_view name)
	{
		return is_srgb_gi_image(name) || tagged_resource(name, "consolation/legends/diffuse_srgb/")
			|| tagged_resource(name, "consolation/legends/reflection_srgb/");
	}

	enum class sampler_colour_space { native, linear, srgb };
	constexpr bool is_model_lighting_image(std::string_view name)
	{
		// Native QoS 10392400 uses the first two names at 1055DD80.
		return name == "$model_lighting0" || name == "$model_lighting1";
	}
	constexpr bool is_bundled_model_lighting_world(std::string_view name)
	{
		return name == "maps/mp/mp_icehotel_bundletest.d3dbsp";
	}
	constexpr sampler_colour_space image_colour_space(std::string_view name, bool bundled_world)
	{
		if (is_srgb_legends_image(name)) return sampler_colour_space::srgb;
		// Only the explicit scaled-UNORM test grid opts in. Retail maps retain
		// their native policy; this is not a global model-lighting/gamma change.
		if (bundled_world && is_model_lighting_image(name)) return sampler_colour_space::linear;
		return sampler_colour_space::native;
	}

	struct sampler_override
	{
		bool owned{};
		unsigned long previous{};
		unsigned long applied{1};

		// Re-read hardware state on each relevant bind: native reset/state-block
		// changes must not be hidden behind a stale converter-owned cache.
		constexpr unsigned long desired(const sampler_colour_space request, const unsigned long current) const
		{
			// A reset/state block may already have replaced our enabled state.
			// Relinquish ownership without restoring a stale pre-reset value.
			if (request != sampler_colour_space::native)
				return request == sampler_colour_space::srgb ? 1UL : 0UL;
			return owned && current == applied ? previous : current;
		}

		constexpr void committed(const sampler_colour_space request, const unsigned long before)
		{
			if (request != sampler_colour_space::native)
			{
				if (!owned || before != applied) previous = before;
				applied = request == sampler_colour_space::srgb ? 1UL : 0UL;
				owned = true;
			}
			else owned = false;
		}
		constexpr unsigned long desired(bool gi, unsigned long current) const
		{ return desired(gi ? sampler_colour_space::srgb : sampler_colour_space::native, current); }
		constexpr void committed(bool gi, unsigned long before)
		{ committed(gi ? sampler_colour_space::srgb : sampler_colour_space::native, before); }
	};

	struct sampler_tracking_snapshot
	{
		std::uintptr_t device{};
		std::array<sampler_override, 16> slots{};
	};
	// Internal serialized renderer boundary. Restoring this bookkeeping does not
	// restore GPU sampler flags; the frame scope must do that first. No COM
	// ownership is transferred; the frame's device snapshot retains the device.
	sampler_tracking_snapshot capture_sampler_tracking() noexcept;
	void restore_sampler_tracking(const sampler_tracking_snapshot& saved) noexcept;
	void invalidate_sampler_tracking() noexcept;
}
