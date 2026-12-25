#include <std_include.hpp>
#include "game/game.hpp"
#include "legends_postfx_pass_bridge.hpp"
#include "legends_postfx_native.hpp"
#include <d3d9.h>

namespace legends_postfx::native
{
	namespace
	{
		pass_sampler_scope pass;
		std::uintptr_t active_owner{};
		std::uintptr_t active_state{};
		IDirect3DDevice9* active_device{}; // Borrowed only inside one serialized draw.
		constexpr std::size_t material_offset = 136; // QoS 103BA590 -> 11055D98.
	}

	bool begin_pass_samplers(const std::uintptr_t owner, void* state, IDirect3DDevice9* device,
		const void* material, const std::span<const pass_sampler_input> inputs) noexcept
	{
		static_assert(sizeof(void*) == 4, "QoS pass bridge requires x86");
		if (active_owner || !device || state != reinterpret_cast<void*>(game::game_offset(0x11055D10)) ||
			*reinterpret_cast<IDirect3DDevice9**>(static_cast<unsigned char*>(state) + state_device_offset) != device ||
			*reinterpret_cast<const unsigned char*>(game::game_offset(0x10E27138))) return false;
		if (!pass.begin(owner, reinterpret_cast<std::uintptr_t>(state), reinterpret_cast<std::uintptr_t>(material), inputs)) return false;
		active_owner = owner; active_state = reinterpret_cast<std::uintptr_t>(state); active_device = device;
		return true;
	}

	bool end_pass_samplers(const std::uintptr_t owner, std::int32_t& error) noexcept
	{
		if (!active_owner || active_owner != owner) { error = E_INVALIDARG; return false; }
		const bool complete = pass.complete(owner);
		error = pass.error();
		if (!complete && error >= 0) error = E_PENDING;
		pass.clear(owner); active_owner = active_state = 0; active_device = nullptr;
		return complete;
	}
	void cancel_pass_samplers(const std::uintptr_t owner) noexcept
	{
		if (!active_owner || owner != active_owner) return;
		pass.clear(owner); active_owner = active_state = 0; active_device = nullptr;
	}

	void observe_pass_sampler(const unsigned stage, const std::uintptr_t state, const std::uintptr_t image) noexcept
	{
		if (!active_owner || state != active_state) return;
		const auto material = *reinterpret_cast<const std::uint32_t*>(state + material_offset);
		if (!pass.matches(state, material, stage)) return;
		if (!pass.accepts_image(state, material, stage, static_cast<std::uint32_t>(image)))
		{ pass.fail(active_owner, E_INVALIDARG); return; }
		const auto owner = active_owner;
		auto* const device = active_device;
		if (*reinterpret_cast<const unsigned char*>(game::game_offset(0x10E27138)) ||
			*reinterpret_cast<IDirect3DDevice9* const*>(state + state_device_offset) != active_device)
		{ pass.fail(active_owner, E_PENDING); return; }
		// Native 10385910 ignores SetTexture HRESULT and updates its cache first.
		// Inspect hardware so a misleading CPU cache cannot count as a good bind.
		IDirect3DBaseTexture9* actual{};
		const auto queried = device->GetTexture(stage, &actual);
		const auto expected = image ? *reinterpret_cast<const std::uint32_t*>(image + 4) : 0;
		const bool matches = expected && reinterpret_cast<std::uintptr_t>(actual) == expected;
		if (actual) actual->Release();
		if (owner != active_owner || device != active_device) return;
		if (FAILED(queried) || !matches)
		{ pass.fail(active_owner, FAILED(queried) ? queried : E_FAIL); return; }
		pass.bind(state, material, stage, static_cast<std::uint32_t>(image),
			[owner, device](unsigned slot, std::uint32_t kind, std::uint32_t value) -> std::int32_t
			{
				if (owner != active_owner || device != active_device ||
					*reinterpret_cast<const unsigned char*>(game::game_offset(0x10E27138))) return E_PENDING;
				return device->SetSamplerState(slot, static_cast<D3DSAMPLERSTATETYPE>(kind), value);
			});
	}
}
