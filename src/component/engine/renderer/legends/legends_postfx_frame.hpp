#pragma once
#include "legends_postfx_frame_policy.hpp"
#include "legends_postfx_quad.hpp"
#include "legends_postfx_literals.hpp"
#include "legends_postfx_plan.hpp"
#include "legends_postfx_map_lease.hpp"
#include <cstdint>
#include <span>

struct IDirect3DDevice9;

namespace legends_postfx
{
	// Caller selects resident images captured at begin, or frame-owned targets;
	// raw pointers cannot escape into pass input setup. sRGB is explicit because
	// the original pipeline changes RT17/18 metadata during blur/blend.
	enum class frame_image { captured_code10, captured_code12, target12, target16, target17, target18 };
	// Input order is the sampler stage, but code_image is independent: extract
	// uses code12 on stage0, blend uses code10/stage0 and code12/stage1.
	struct frame_input { frame_image source; bool srgb; std::uint32_t code_image; };
	// Dormant QoS PC 1.1 compatibility scope. No instance, hooks or activation.
	// Stable owner must outlive rendering. All calls are serialized with native
	// graphics recovery. Destruction is a shutdown-only release, NOT a GPU restore;
	// rendering may not resume afterward without native reset/reinitialization.
	class frame_owner
	{
		struct impl;
		std::unique_ptr<impl> impl_;
		bool retain_assets(map_bloom_lease&& lease) noexcept;
		void release_idle_assets() noexcept;
		friend bloom_execute_result execute_bloom(frame_owner&, bloom_request, map_bloom_lease&&);
	public:
		frame_owner();
		~frame_owner();
		frame_owner(const frame_owner&) = delete;
		frame_owner& operator=(const frame_owner&) = delete;
		bool publish_ready(IDirect3DDevice9* device);
		frame_begin_result begin(std::uint32_t display_width, std::uint32_t display_height);
		bool bind(std::uint32_t legends_target);
		// After seven private draws, bind verified target23 only when it aliases
		// the frame-entry 1/23 surfaces retained by the GPU snapshot. Full-target
		// output only; the eighth draw must be the bundled bloom_blend material.
		bool bind_output();
		// Captured code12 must be a retained, unchanged 2D scene of this size;
		// private allocation sizes and entry/output ownership must match the plan.
		bool matches_bloom_context(const bloom_plan& plan, bloom_math::dimensions scene) const noexcept;
		// Image IDs are borrowed only for the current ready frame. Never cache
		// them across finish(), release, resize or native reset.
		std::uint32_t image(std::uint32_t legends_target) const noexcept;
		// Supply every stable pixel literal in native argument order. The frame
		// owns immutable per-draw copies through recovery; resident assets stay
		// untouched. Downscale has no literals. Maximum eight draws per frame.
		bool draw(const void* material, const native::quad_window& uv, std::span<const frame_input> inputs,
			std::span<const native::pixel_literal> constants);
		bool finish();
		// MUST succeed before native 103BD440 frees stock targets. Rewinds borrowed
		// CPU ownership then drops snapshots/leases WITHOUT any D3D state calls.
		// False means reentry/still-owned resources: teardown must not proceed.
		bool before_native_release() noexcept;
		frame_phase phase() const noexcept;
		std::int32_t last_error() const noexcept;
	};
	// Consumes graph protection on accepted entry; settings/materials come from the same
	// owned map snapshot. No caller-supplied bare graph can enter native drawing.
	// On recovery_required the frame retains the claim until explicit teardown.
	bloom_execute_result execute_bloom(frame_owner& frame, bloom_request request, map_bloom_lease&& assets);
}
