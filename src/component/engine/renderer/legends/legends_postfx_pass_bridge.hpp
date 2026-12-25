#pragma once
#include "legends_postfx_pass_sampler.hpp"

struct IDirect3DDevice9;

namespace legends_postfx::native
{
	// Internal serialized bridge into the existing sampler detour. No new hook
	// or activation. Owner/device/asset lifetime is retained by frame_owner.
	bool begin_pass_samplers(std::uintptr_t owner, void* state, IDirect3DDevice9* device,
		const void* material, std::span<const pass_sampler_input> inputs) noexcept;
	// Returns completion before clearing. On incomplete/failed binds the caller
	// MUST enter frame recovery; clearing does not roll back any GPU state.
	bool end_pass_samplers(std::uintptr_t owner, std::int32_t& error) noexcept;
	void cancel_pass_samplers(std::uintptr_t owner) noexcept;
	// Called after native sampler binding AND after GI ownership restoration.
	void observe_pass_sampler(unsigned stage, std::uintptr_t state, std::uintptr_t image) noexcept;
}
