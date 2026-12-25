#pragma once
#include "legends_postfx_native.hpp"
#include <array>
#include <cstring>

namespace legends_postfx::native
{
	// Opaque QoS PC 1.1 compatibility snapshot, NOT a restored field-by-field ABI.
	// Source 103857D0 clears 0x1300; state 10388F90 clears 0xAE0. Reset's backup
	// at 110567F0 independently follows global state 11055D10 + 0xAE0. Pointer
	// ownership is not transferred by these copies. Use only within one live,
	// serialized backend frame with resident assets and an empty tess buffer.
	// Replace this fixed-build boundary when a verified native scoped-context
	// API/layout is available; never generalize the sizes to another game build.
	struct context_snapshot
	{
		std::array<std::byte, 0x1300> source;
		std::array<std::byte, 0xae0> state;
		std::array<render_target_record, 4> targets;
		std::array<std::uint32_t, 4> tess;

		void capture(const void* live_source, const void* live_state,
			const render_target_record* live_targets, const std::uint32_t* live_tess) noexcept
		{
			std::memcpy(source.data(), live_source, source.size());
			std::memcpy(state.data(), live_state, state.size());
			std::memcpy(targets.data(), live_targets, sizeof(targets));
			std::memcpy(tess.data(), live_tess, sizeof(tess));
		}

		// Normal path: GPU must already be restored. Release/reset path: native
		// teardown must follow without rendering. Never resume with only this copy.
		void restore(void* live_source, void* live_state,
			render_target_record* live_targets, std::uint32_t* live_tess) const noexcept
		{
			std::memcpy(live_targets, targets.data(), sizeof(targets));
			std::memcpy(live_source, source.data(), source.size());
			std::memcpy(live_state, state.data(), state.size());
			std::memcpy(live_tess, tess.data(), sizeof(tess));
		}
	};
}
