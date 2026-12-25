#pragma once
#include "legends_postfx_native.hpp"
#include <cmath>

namespace legends_postfx::native
{
	// Relevant GfxViewport/depth cache fields, adapted from KisakCOD r_state.cpp.
	// QoS PC 10385250 and 10384F70 verify offsets; 10111A20 verifies the
	// four rectangle words followed by float MinZ/MaxZ in D3DVIEWPORT9.
	struct viewport_record
	{
		std::int32_t x, y, width, height;
	};
	static_assert(sizeof(viewport_record) == 16);

	struct viewport_snapshot
	{
		viewport_record viewport;
		std::uint32_t depth_range_type; // Opaque saved cache word, not a restored enum.
		float near_value, far_value;
	};
	static_assert(sizeof(viewport_snapshot) == 28);
	static_assert(offsetof(viewport_snapshot, near_value) == 20);
	static_assert(offsetof(viewport_snapshot, far_value) == 24);
	inline constexpr std::size_t state_viewport_offset = 2756;
	inline constexpr std::size_t state_depth_range_offset = 156;

	inline bool viewport_fits(const viewport_snapshot& saved, const std::uint32_t width,
		const std::uint32_t height) noexcept
	{
		const auto& v = saved.viewport;
		if (!width || !height || width > 65535 || height > 65535 ||
			v.x < 0 || v.y < 0 || v.width <= 0 || v.height <= 0 ||
			!std::isfinite(saved.near_value) || !std::isfinite(saved.far_value) ||
			saved.near_value < 0 || saved.near_value > saved.far_value || saved.far_value > 1) return false;
		// Subtract only after checking the origin; never overflow signed x+width.
		const auto x = static_cast<std::uint32_t>(v.x), y = static_cast<std::uint32_t>(v.y);
		return x <= width && y <= height && static_cast<std::uint32_t>(v.width) <= width - x &&
			static_cast<std::uint32_t>(v.height) <= height - y;
	}

	enum class viewport_restore_status { invalid, device_failed, restored };
	struct viewport_restore_result
	{
		viewport_restore_status status;
		std::int32_t hresult;
	};

	// Shared decision path for the native adapter and portable fault tests.
	// Callbacks must not throw; commit must not fail after a successful submit.
	template <typename Submit, typename Commit>
	viewport_restore_result restore_viewport_transaction(const viewport_snapshot& saved,
		const std::uint32_t width, const std::uint32_t height, Submit&& submit, Commit&& commit)
	{
		if (!viewport_fits(saved, width, height))
			return {viewport_restore_status::invalid, static_cast<std::int32_t>(0x80070057u)};
		// Deliberately submit even when the rectangle has not changed: MinZ or
		// MaxZ may differ, and the engine's normal rectangle cache cannot detect it.
		const std::int32_t error = submit(saved);
		if (error < 0) return {viewport_restore_status::device_failed, error};
		commit(saved);
		return {viewport_restore_status::restored, error};
	}

	// Dormant backend-thread adapters. Restore the destination target first.
	// This restores ONLY rectangle/depth caches and D3D viewport, not shader,
	// source-view matrices, target table, code-image or sampler state.
	bool capture_viewport(void* state, viewport_snapshot& result);
	viewport_restore_result restore_viewport(void* state, const viewport_snapshot& saved);
}
