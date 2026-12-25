#pragma once
#include <cstdint>
#include <limits>

namespace legends_postfx
{
	constexpr bool same_device_epoch(const std::uintptr_t saved, const std::uint64_t saved_epoch,
		const std::uintptr_t current, const std::uint64_t current_epoch) noexcept
	{
		return saved && saved == current && saved_epoch == current_epoch;
	}

	struct device_token
	{
		std::uintptr_t device{};
		std::uint64_t epoch{};
		const void* owner{};
	};

	// Serialized graphics-owner policy, not a thread-safe notification bus.
	// QoS 103BD440 is shared by reset and shutdown: invalidate BEFORE that
	// release boundary, restore any borrowed CPU table ownership, then release
	// every private lease/state block/default-pool object BEFORE native Reset.
	// Publish readiness only after native recovery and context setup complete.
	// No native observer is installed by this class. Its stable owner must outlive
	// every issued token/snapshot; do not replace it during a device's lifetime.
	class device_lifecycle
	{
		std::uintptr_t device_{};
		std::uint64_t epoch_{};
		bool ready_{};
	public:
		device_lifecycle() = default;
		device_lifecycle(const device_lifecycle&) = delete;
		device_lifecycle& operator=(const device_lifecycle&) = delete;

		bool publish_ready(const std::uintptr_t device) noexcept
		{
			if (!device || ready_ || epoch_ == (std::numeric_limits<std::uint64_t>::max)()) return false;
			device_ = device;
			ready_ = true;
			return true;
		}

		void invalidate_before_release() noexcept
		{
			ready_ = false;
			device_ = 0;
			// Never wrap into an old token generation. Exhaustion stays disabled.
			if (epoch_ != (std::numeric_limits<std::uint64_t>::max)()) ++epoch_;
		}

		bool is_ready() const noexcept { return ready_; }
		device_token token_for(const std::uintptr_t device) const noexcept
		{
			return ready_ && device && device == device_ ? device_token{device_, epoch_, this} : device_token{};
		}
		bool is_current(const device_token& token) const noexcept
		{
			return ready_ && token.owner == this && same_device_epoch(token.device, token.epoch, device_, epoch_);
		}
	};
}
