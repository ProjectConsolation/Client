#pragma once
#include "legends_postfx_native.hpp"
#include "legends_postfx_lifecycle.hpp"
#include <array>
#include <memory>
#include <utility>

struct IDirect3DDevice9;
struct IDirect3DTexture9;
struct IDirect3DSurface9;

namespace legends_postfx
{
	struct resource_key
	{
		std::uintptr_t device;
		std::uint64_t generation; // Explicit reset epoch; a device pointer can be reused.
		std::uint32_t display_width, display_height;
		std::uintptr_t lifecycle_owner{};
		bool operator==(const resource_key&) const = default;
	};

	struct target_layout
	{
		std::uint32_t source_index, native_slot, width, height;
	};

	inline bool make_target_layout(const resource_key& key, std::array<target_layout, 4>& result) noexcept
	{
		if (!key.device || !key.display_width || !key.display_height ||
			key.display_width > 0x7fffffff || key.display_height > 0x7fffffff) return false;
		std::array<target_layout, 4> pending{};
		constexpr std::array<unsigned, 4> source_indices{12, 16, 17, 18};
		constexpr std::array<unsigned, 4> divisors{2, 4, 8, 8};
		for (unsigned i = 0; i < pending.size(); ++i)
		{
			// Original Legends AC40B0 descriptors, then AC8DA0 allocation rounding.
			const auto w = ((key.display_width / 8 * 8) / divisors[i] + 4) / 8 * 8;
			const auto h = ((key.display_height / 8 * 8) / divisors[i] + 4) / 8 * 8;
			if (!w || !h || w > 65535 || h > 65535) return false;
			pending[i] = {source_indices[i], 11 + i, w, h};
		}
		result = pending;
		return true;
	}

	template <typename Resource>
	struct target_resource_set
	{
		resource_key key{};
		std::array<target_layout, 4> layout{};
		std::array<std::unique_ptr<Resource>, 4> targets{};
	};

	enum class acquire_status { ready, reused, busy, invalid, unavailable, allocation_failed };

	template <typename Resource>
	struct resource_acquisition
	{
		std::shared_ptr<const target_resource_set<Resource>> lease;
		acquire_status status;
	};

	// Single backend-thread ownership/transaction core (not thread-safe).
	// A lease MUST outlive all
	// native table, code-image and sampler references to its records. No native
	// binding cleanup is implied by dropping it; the future frame scope owns that.
	template <typename Resource>
	class resource_bank
	{
		std::shared_ptr<const target_resource_set<Resource>> current_;
	public:
		resource_bank() = default;
		resource_bank(const resource_bank&) = delete;
		resource_bank& operator=(const resource_bank&) = delete;

		template <typename Make>
		resource_acquisition<Resource> acquire(const resource_key& key, Make&& make)
		{
			std::array<target_layout, 4> layout{};
			if (!make_target_layout(key, layout)) return {{}, acquire_status::invalid};
			if (current_ && current_->key == key) return {current_, acquire_status::reused};
			if (current_ && current_.use_count() != 1) return {{}, acquire_status::busy};
			try
			{
				auto pending = std::make_shared<target_resource_set<Resource>>();
				pending->key = key;
				pending->layout = layout;
				for (unsigned i = 0; i < pending->targets.size(); ++i)
				{
					pending->targets[i] = make(layout[i], i);
					if (!pending->targets[i]) return {{}, acquire_status::allocation_failed};
				}
				// Publish only a complete set; failed replacements retain old ownership.
				current_ = std::move(pending);
				return {current_, acquire_status::ready};
			}
			catch (...)
			{
				return {{}, acquire_status::allocation_failed};
			}
		}

		bool clear_if_unleased() noexcept
		{
			if (current_ && current_.use_count() != 1) return false;
			current_.reset();
			return true;
		}
	};

	class render_target_resource
	{
		friend class resource_pool;
		native::image_record image_{};
		IDirect3DTexture9* texture_{};
		IDirect3DSurface9* surface_{};
		IDirect3DDevice9* device_{};
		render_target_resource() = default;
	public:
		render_target_resource(const render_target_resource&) = delete;
		render_target_resource& operator=(const render_target_resource&) = delete;
		~render_target_resource();
		native::render_target_record record() const noexcept;
	};

	// Dormant DEFAULT-pool allocator. No global instance or renderer/reset hook.
	// Construction, acquire, all lease release and destruction are backend-thread
	// operations, before the engine tears down graphics synchronization.
	// Caller must detach native references, release leases, and successfully
	// clear_if_unleased BEFORE Reset/shutdown, then advance the reset generation.
	class resource_pool
	{
		resource_bank<render_target_resource> bank_;
		std::int32_t last_error_{};
	public:
		resource_acquisition<render_target_resource> acquire(IDirect3DDevice9* device,
			const device_lifecycle& lifecycle, std::uint32_t display_width, std::uint32_t display_height);
		bool clear_if_unleased() noexcept { return bank_.clear_if_unleased(); }
		std::int32_t last_error() const noexcept { return last_error_; }
	};
}
