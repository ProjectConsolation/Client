#pragma once
#include "legends_postfx_plan.hpp"
#include "legends_postfx_frame_policy.hpp"

namespace legends_postfx
{
	struct bloom_request
	{
		std::uint32_t display_width, display_height;
		bloom_math::dimensions scene;
		bloom_math::float4 window;
		bool scene_srgb;
		std::array<bool, 4> target_srgb;
		std::uint32_t view_groups;
		selected_bloom settings;
	};
	// Indexed by bloom_role, not draw index (downscale is used three times).
	struct bloom_materials { std::array<const void*, 6> roles{}; };
	enum class bloom_execute_status { invalid, disabled, unsupported, unavailable, failed, recovery_required, submitted };
	struct bloom_execute_result
	{
		bloom_execute_status status;
		unsigned completed_draws{};
		bool output_attempted{};
	};
	enum class bloom_handoff { native_fallback, replaced, abort_frame };
	// Decision for the native primary-glow draw boundary, not permission to
	// continue the frame after an arbitrary failure. finish restores state, not
	// pixels: once output was attempted, repeating the stock blend is unsafe.
	// abort_frame requires explicit owner/DB-lease cleanup followed by a verified
	// native non-returning frame-error route; skipping this one quad is NOT enough.
	constexpr bloom_handoff handoff_after_bloom(const bloom_execute_result result, const frame_phase phase) noexcept
	{
		// An 'unavailable' result may mean an older transaction still owns state.
		// Never infer that the native fallback is safe from that status alone.
		if (phase != frame_phase::idle) return bloom_handoff::abort_frame;
		if (result.status == bloom_execute_status::submitted)
			return result.completed_draws == 8 && result.output_attempted
				? bloom_handoff::replaced : bloom_handoff::abort_frame;
		if (result.status == bloom_execute_status::recovery_required || result.output_attempted ||
			result.completed_draws > 7) return bloom_handoff::abort_frame;
		if (result.status == bloom_execute_status::failed) return bloom_handoff::native_fallback;
		// Preflight/disabled/busy outcomes must not have submitted private draws.
		switch (result.status)
		{
		case bloom_execute_status::invalid:
		case bloom_execute_status::disabled:
		case bloom_execute_status::unsupported:
		case bloom_execute_status::unavailable:
			return result.completed_draws == 0 ? bloom_handoff::native_fallback : bloom_handoff::abort_frame;
		default: return bloom_handoff::abort_frame;
		}
	}

	// Backend executes the native frame boundary; portable tests inject failures
	// at every call. No frame instance/hook is created here. preflight MUST be
	// read-only; begin must report its ownership/result without throwing (the
	// native frame transaction catches capture/prepare exceptions). validate
	// runs after capture and before the first private draw.
	// finish restores STATE, not pixels. A caller must never treat output_attempted
	// as permission to repeat a blend or silently fall back to another pipeline.
	template <typename Backend>
	bloom_execute_result execute_bloom_transaction(Backend& backend, const bloom_request& request,
		const bloom_materials& materials)
	{
		const auto planned = make_bloom_plan(request.display_width, request.display_height, request.scene, request.window,
			request.scene_srgb, request.target_srgb, request.view_groups, request.settings);
		if (planned.status == bloom_plan_status::disabled) return {bloom_execute_status::disabled};
		if (planned.status == bloom_plan_status::unsupported) return {bloom_execute_status::unsupported};
		if (!planned.plan) return {bloom_execute_status::invalid};
		// The current native quad/output adapter is full-target only. Reject a
		// subview before capture rather than stretching it over unrelated pixels.
		if (request.window != bloom_math::float4{0, 0, 1, 1}) return {bloom_execute_status::unsupported};
		if (backend.phase() != frame_phase::idle) return {bloom_execute_status::unavailable};
		try { if (!backend.preflight(*planned.plan, materials)) return {bloom_execute_status::invalid}; }
		catch (...) { return {bloom_execute_status::invalid}; }
		const auto entered = backend.begin(request.display_width, request.display_height);
		if (entered != frame_begin_result::ready && entered != frame_begin_result::recovery_required)
			return {bloom_execute_status::unavailable};
		bloom_execute_result result{bloom_execute_status::failed};
		try
		{
			if (entered == frame_begin_result::ready && backend.validate(*planned.plan, request.scene))
			{
				for (const auto& draw : planned.plan->draws)
				{
					if (!backend.bind(draw.target)) break;
					if (draw.target == bloom_image::output) result.output_attempted = true;
					if (!backend.draw(draw, materials.roles[static_cast<unsigned>(draw.role)])) break;
					++result.completed_draws;
				}
			}
		}
		catch (...) { /* Keep the captured frame owned until finish commits. */ }
		try
		{
			if (!backend.finish()) { result.status = bloom_execute_status::recovery_required; return result; }
		}
		catch (...) { result.status = bloom_execute_status::recovery_required; return result; }
		if (result.completed_draws == 8) result.status = bloom_execute_status::submitted;
		return result;
	}

	// The native executor is declared with frame_owner in frame.hpp: unlike the
	// portable transaction, it requires a move-only map DB read lease, not bare
	// material pointers. It retains that lease across failed restoration.
}
