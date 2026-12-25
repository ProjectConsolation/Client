#pragma once
#include "legends_postfx_map.hpp"
#include <utility>
#include <type_traits>

namespace legends_postfx
{
	struct bloom_render_assets
	{
		std::uintptr_t world{};
		selected_bloom settings{};
		bloom_materials materials;
	};
	static_assert(std::is_trivially_copyable_v<bloom_render_assets>);
	// Move-only ownership of native DB read protection plus a fixed-size copy of
	// selected parameters/material identities. The map-state guard is held ONLY
	// while copying this snapshot, never during GPU work or recovery retention.
	// No allocation, lookup, enumeration or waiting is permitted in Operations.
	// Keep this lease until every dependent frame has finished GPU+CPU restore,
	// or before_native_release has rewound CPU ownership. In particular, retain
	// it on recovery_required; a generation token alone cannot replace this lease.
	// Never trigger a map/DB transition or native recovery while holding it:
	// the graphics owner must release its frame, then this lease, before teardown.
	template <typename Operations>
	class basic_map_bloom_lease
	{
		Operations* operations_{};
		std::uintptr_t counter_{};
		bloom_render_assets assets_{};
		basic_map_bloom_lease(Operations& operations, std::uintptr_t counter, bloom_render_assets assets) noexcept
			: operations_(&operations), counter_(counter), assets_(assets) {}
	public:
		basic_map_bloom_lease(const basic_map_bloom_lease&) = delete;
		basic_map_bloom_lease& operator=(const basic_map_bloom_lease&) = delete;
		basic_map_bloom_lease& operator=(basic_map_bloom_lease&&) = delete;
		basic_map_bloom_lease(basic_map_bloom_lease&& other) noexcept
			: operations_(std::exchange(other.operations_, nullptr)), counter_(std::exchange(other.counter_, 0)),
			assets_(other.assets_) {}
		~basic_map_bloom_lease()
		{
			if (!operations_) return;
			// The map guard was already released during acquisition. Only native
			// DB read ownership still pins the borrowed material/shader graphs.
			operations_->end_db(counter_);
		}
		const bloom_render_assets* get() const noexcept { return operations_ ? &assets_ : nullptr; }
		static std::optional<basic_map_bloom_lease> acquire(Operations& operations, std::uintptr_t world) noexcept
		{
			static_assert(noexcept(operations.try_db()) && noexcept(operations.try_state()) &&
				noexcept(operations.snapshot(world)) && noexcept(operations.end_state()) && noexcept(operations.end_db(0)));
			if (!world) return {};
			const auto counter = operations.try_db();
			if (!counter) return {};
			if (!operations.try_state()) { operations.end_db(*counter); return {}; }
			const auto assets = operations.snapshot(world);
			operations.end_state();
			if (!assets)
			{
				operations.end_db(*counter); return {};
			}
			return basic_map_bloom_lease(operations, *counter, *assets);
		}
	};

	// Native adapter declarations only; no Windows or foreign ABI structures
	// leak into the portable ownership policy. Stable singleton outlives leases.
	struct native_map_access
	{
		std::optional<std::uintptr_t> try_db() noexcept;
		bool try_state() noexcept;
		std::optional<bloom_render_assets> snapshot(std::uintptr_t world) noexcept;
		void end_state() noexcept;
		void end_db(std::uintptr_t counter) noexcept;
	};
	using map_bloom_lease = basic_map_bloom_lease<native_map_access>;
	// Internal backend entry, not called by rendering yet. Missing/stale/busy
	// returns empty without spinning. No independent permission to enable bloom.
	std::optional<map_bloom_lease> try_acquire_map_bloom(std::uintptr_t world) noexcept;
}
