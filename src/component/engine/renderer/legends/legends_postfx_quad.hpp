#pragma once
#include "legends_postfx_native.hpp"
#include <cmath>
#include <string_view>
#include <span>

namespace legends_postfx::native
{
	struct quad_window { float s0, t0, s1, t1; };
	inline bool valid_quad_window(const quad_window& uv) noexcept
	{
		// Source convolution offsets can deliberately extend beyond [0,1].
		// The shader's c31 clamp, not a geometry clamp, limits those fetches.
		return std::isfinite(uv.s0) && std::isfinite(uv.t0) && std::isfinite(uv.s1) && std::isfinite(uv.t1) &&
			uv.s0 < uv.s1 && uv.t0 < uv.t1 && std::isfinite(uv.s1 - uv.s0) && std::isfinite(uv.t1 - uv.t0);
	}

	inline bool bloom_material_name(std::string_view name) noexcept
	{
		constexpr std::string_view prefix = "consolation/legends/";
		if (!name.starts_with(prefix)) return false;
		name.remove_prefix(prefix.size());
		const auto separator = name.find('/');
		if (separator == std::string_view::npos) return false;
		const auto map = name.substr(0, separator);
		if (!map.starts_with("mp_") || map.size() < 4 || map.size() > 48) return false;
		for (const auto c : map)
			if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
		const auto role = name.substr(separator + 1);
		return role == "bloom_downscale" || role == "bloom_extract" || role == "bloom_blend" ||
			role == "bloom_compact" || role == "bloom_horizontal" || role == "bloom_vertical";
	}

	enum class quad_draw_result { invalid, submitted };
	// Dormant backend-thread adapter to QoS 103B8530. Only full-target viewport
	// behavior is supported here; a subview's final blend needs its own rectangle.
	// Requires the global native command context and resident, verified bundle
	// assets. Caller owns all code-image/constant/sampler/target setup and cleanup.
	// 'submitted' means CPU draw dispatch, not proof of GPU acceptance or pixels.
	quad_draw_result draw_full_target_quad(void* state, void* source, const void* material, const quad_window& uv);
	// Verify the resident bundled graph's native argument partitions and exact
	// code-image mapping before the frame writes inputs or submits a draw.
	bool valid_bloom_material_inputs(const void* material, std::span<const std::uint32_t> code_images);
}
