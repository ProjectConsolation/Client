#pragma once
#include "legends_postfx_assets.hpp"
#include <limits>

namespace legends_postfx
{
	inline constexpr std::string_view bloom_test_map = "mp_icehotel_bundletest";
	inline constexpr std::string_view bloom_test_world = "maps/mp/mp_icehotel_bundletest.d3dbsp";
	constexpr bool native_recovery_complete(std::uint32_t native_return) noexcept
	{
		// Caller tests AL, not the undefined upper bytes of the native char result.
		return (native_return & 0xffu) == 1u;
	}
	struct map_asset_ticket
	{
		const void* owner{};
		std::uint64_t generation{};
		std::uintptr_t world{};
	};
	// Externally serialized publication policy. It neither acquires native DB
	// ownership nor pins graphs. A render consumer MUST hold the native DB read
	// lock as well as this owner's serialization before borrowing the value.
	class map_asset_state
	{
		std::uint64_t generation_{};
		std::uintptr_t world_{};
		bool pending_{};
		std::optional<bundled_bloom_assets> assets_;
	public:
		map_asset_state() = default;
		map_asset_state(const map_asset_state&) = delete;
		map_asset_state& operator=(const map_asset_state&) = delete;
		void invalidate() noexcept
		{
			assets_.reset(); world_ = 0; pending_ = false;
			if (generation_ != (std::numeric_limits<std::uint64_t>::max)()) ++generation_;
		}
		map_asset_ticket begin(std::string_view world_name, std::uintptr_t world) noexcept
		{
			invalidate();
			if (world_name != bloom_test_world || !world || generation_ == (std::numeric_limits<std::uint64_t>::max)()) return {};
			world_ = world; pending_ = true;
			return {this, generation_, world};
		}
		bool publish(const map_asset_ticket& ticket, bundled_bloom_assets assets)
		{
			if (!pending_ || ticket.owner != this || ticket.generation != generation_ || ticket.world != world_ ||
				assets.settings.map != bloom_test_map || assets.settings.automatic_activation ||
				!std::all_of(assets.materials.roles.begin(), assets.materials.roles.end(), [](const void* value) { return value != nullptr; })) return false;
			assets_ = std::move(assets); pending_ = false;
			return true;
		}
		bool ready(std::uintptr_t world) const noexcept { return world && world == world_ && assets_.has_value(); }
		// Caller holds both native DB read ownership and map-state serialization.
		const bundled_bloom_assets* peek(std::uintptr_t world) const noexcept
		{ return ready(world) ? &*assets_ : nullptr; }
	};
	// No DB, graphics or engine calls; safe notification from the existing
	// loader/linker adapters and native pre-unload observer. Does not enable bloom.
	void invalidate_map_bloom() noexcept;
}
