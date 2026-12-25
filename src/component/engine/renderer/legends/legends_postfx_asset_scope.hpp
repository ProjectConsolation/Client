#pragma once
#include "legends_postfx_frame_policy.hpp"
#include <optional>
#include <type_traits>
#include <utility>

namespace legends_postfx
{
	// Serialized owner of borrowed shader/material graphs. Declare before the
	// dependent frame transaction so that it is destroyed AFTER that transaction.
	// A nonlocal engine error must explicitly release the dependent frame and
	// this scope first; do not expect longjmp to invoke its destructor.
	template <typename Lease>
	class frame_asset_scope
	{
		std::optional<Lease> lease_;
	public:
		static_assert(std::is_nothrow_move_constructible_v<Lease> && std::is_nothrow_destructible_v<Lease>);
		frame_asset_scope() = default;
		frame_asset_scope(const frame_asset_scope&) = delete;
		frame_asset_scope& operator=(const frame_asset_scope&) = delete;
		bool hold(Lease&& lease, const frame_phase phase) noexcept
		{
			if (lease_ || phase != frame_phase::idle || !lease.get()) return false;
			lease_.emplace(std::move(lease));
			return true;
		}
		auto get() const noexcept { return lease_ ? lease_->get() : nullptr; }
		bool release_idle(const frame_phase phase) noexcept
		{
			if (phase != frame_phase::idle) return false;
			lease_.reset();
			return true;
		}
		// release() can rewind CPU ownership but still fail to clear all private
		// resources. Retain graph protection until the entire release succeeds.
		bool release_after_native_cleanup(const bool released, const frame_phase phase) noexcept
		{
			return released && release_idle(phase);
		}
	};
}
