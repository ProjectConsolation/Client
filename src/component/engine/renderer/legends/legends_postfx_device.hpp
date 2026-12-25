#pragma once
#include "legends_postfx_device_policy.hpp"
#include <array>
#include <memory>

struct IDirect3DDevice9;
struct IDirect3DStateBlock9;
struct IDirect3DSurface9;

namespace legends_postfx
{
	// Dormant, read-only capture and explicit restore boundary. No hooks/global
	// instance and no automatic destructor restore. Destruction only releases the
	// captured COM references; it never means that rendering state was restored.
	// The caller must keep this snapshot AND the private-target lease alive after
	// a failed restore and must not resume rendering with uncommitted CPU caches.
	// Release before Reset and advance the epoch; never apply across a Reset.
	// The serialized lifecycle owner must outlive this snapshot. Tokens are
	// owner-specific, not caller-supplied generation numbers.
	class device_snapshot
	{
		IDirect3DDevice9* device_{};
		IDirect3DStateBlock9* block_{};
		std::array<IDirect3DSurface9*, 4> colors_{};
		IDirect3DSurface9* depth_{};
		std::array<std::uint32_t, 6> viewport_{};
		std::uint32_t target_count_{};
		device_token token_{};
		device_snapshot() = default;
	public:
		device_snapshot(const device_snapshot&) = delete;
		device_snapshot& operator=(const device_snapshot&) = delete;
		~device_snapshot();
		static std::unique_ptr<device_snapshot> capture(IDirect3DDevice9* device,
			const device_lifecycle& lifecycle, std::int32_t& error);
		device_restore_result restore(IDirect3DDevice9* current, const device_lifecycle& lifecycle);
		std::uint32_t target_count() const noexcept { return target_count_; }
		std::uintptr_t color_surface(const unsigned index) const noexcept
		{
			return index < colors_.size() ? reinterpret_cast<std::uintptr_t>(colors_[index]) : 0;
		}
		std::uintptr_t depth_surface() const noexcept { return reinterpret_cast<std::uintptr_t>(depth_); }
		const std::array<std::uint32_t, 6>& viewport_words() const noexcept { return viewport_; }
	};
}
