#pragma once
#include <cstdint>
#include <initializer_list>
#include "legends_postfx_lifecycle.hpp"

namespace legends_postfx
{
	enum class device_restore_step { invalid, unavailable, clear_color, clear_depth, color, depth, state_block, viewport, complete };
	struct device_restore_result
	{
		device_restore_step step;
		std::uint32_t target;
		std::int32_t hresult;
		bool complete() const noexcept { return step == device_restore_step::complete; }
	};

	// Single backend thread; no Reset/reentrant rendering during this sequence.
	// Clear secondary targets/depth before replacing RT0: the current targets may
	// have incompatible dimensions/MSAA. Apply shader/sampler state and viewport
	// last, after all SetRenderTarget calls that can reset the hardware viewport.
	// Failure leaves a partially restored device. The caller must retain every
	// snapshot/reference and retry or recover; CPU caches are NOT committed here.
	template <typename Apply>
	device_restore_result restore_device_transaction(const std::uint32_t target_count, Apply&& apply)
	{
		if (!target_count || target_count > 4)
			return {device_restore_step::invalid, 0, static_cast<std::int32_t>(0x80070057u)};
		auto issue = [&](const device_restore_step step, const std::uint32_t target)
		{
			return device_restore_result{step, target, apply(step, target)};
		};
		for (unsigned i = 1; i < target_count; ++i)
		{
			const auto result = issue(device_restore_step::clear_color, i);
			if (result.hresult < 0) return result;
		}
		for (const auto step : {device_restore_step::clear_depth, device_restore_step::color})
		{
			const auto result = issue(step, 0);
			if (result.hresult < 0) return result;
		}
		for (unsigned i = 1; i < target_count; ++i)
		{
			const auto result = issue(device_restore_step::color, i);
			if (result.hresult < 0) return result;
		}
		for (const auto step : {device_restore_step::depth, device_restore_step::state_block, device_restore_step::viewport})
		{
			const auto result = issue(step, 0);
			if (result.hresult < 0) return result;
		}
		return {device_restore_step::complete, 0, 0};
	}
}
