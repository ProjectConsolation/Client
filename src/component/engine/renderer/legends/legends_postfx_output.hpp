#pragma once
#include "legends_postfx_native.hpp"

namespace legends_postfx::native
{
	constexpr bool same_target(const render_target_record& a, const render_target_record& b) noexcept
	{
		return a.image == b.image && a.color_surface == b.color_surface && a.depth_surface == b.depth_surface &&
			a.width == b.width && a.height == b.height;
	}

	// Only the observed 1/23 output handoff. A frame which entered elsewhere
	// cannot infer output ownership from the global table. The GPU snapshot
	// retains the captured color/depth COM surfaces; no extra target lease is
	// implied by a copied native record. Revalidate this match before binding.
	constexpr bool output_aliases_capture(std::uint32_t captured_id, const render_target_record& captured,
		const render_target_record& output) noexcept
	{
		return surface_only_target(captured_id) && preflight(captured_id, 23, output) != bind_result::invalid &&
			captured.color_surface == output.color_surface && captured.depth_surface == output.depth_surface &&
			captured.width == output.width && captured.height == output.height;
	}

	// Surface identities must be acquired from the actual sampled texture and
	// destination. Image records alone cannot detect surface-only destinations
	// or different image/texture wrappers aliasing the same resource.
	constexpr bool feedback_safe(std::uintptr_t sampled_surface_identity, std::uintptr_t output_surface_identity) noexcept
	{
		return sampled_surface_identity && output_surface_identity && sampled_surface_identity != output_surface_identity;
	}

	// Shared native/fault-test acquisition and release policy. Backend calls
	// must not throw. Every returned nonnull COM interface is released, including
	// unusual failure-with-pointer cases; no borrowed output surface is released.
	template <typename Backend>
	bool inspect_feedback(Backend& backend, std::uintptr_t texture, std::uintptr_t output, std::int32_t& error)
	{
		constexpr auto invalid = static_cast<std::int32_t>(0x80070057u);
		constexpr auto failed = static_cast<std::int32_t>(0x80004005u);
		if (!texture || !output || !backend.is_2d(texture)) { error = invalid; return false; }
		std::uintptr_t sampled{}, input_identity{}, output_identity{};
		struct cleanup
		{
			Backend& backend;
			std::uintptr_t& sampled;
			std::uintptr_t& input;
			std::uintptr_t& output;
			~cleanup() { if (output) backend.release(output); if (input) backend.release(input); if (sampled) backend.release(sampled); }
		} owned{backend, sampled, input_identity, output_identity};
		error = backend.surface_level_zero(texture, sampled);
		if (error < 0 || !sampled) { if (error >= 0) error = failed; return false; }
		error = backend.identity(sampled, input_identity);
		if (error < 0 || !input_identity) { if (error >= 0) error = failed; return false; }
		error = backend.identity(output, output_identity);
		if (error < 0 || !output_identity) { if (error >= 0) error = failed; return false; }
		if (!feedback_safe(input_identity, output_identity)) { error = invalid; return false; }
		return true;
	}
}
