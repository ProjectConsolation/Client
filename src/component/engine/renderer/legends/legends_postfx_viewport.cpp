#include <std_include.hpp>
#include "game/game.hpp"
#include "legends_postfx_viewport.hpp"
#include <cstring>
#include <bit>

namespace legends_postfx::native
{
	namespace
	{
		bool bound_target(void* state, render_target_record& target)
		{
			if (!state) return false;
			const auto* bytes = static_cast<const unsigned char*>(state);
			if (!*reinterpret_cast<void* const*>(bytes + state_device_offset)) return false;
			const auto id = *reinterpret_cast<const std::uint32_t*>(bytes + state_target_offset);
			if (!supported_target(id)) return false;
			std::memcpy(&target, reinterpret_cast<const void*>(game::game_offset(0x11147390) +
				id * sizeof(render_target_record)), sizeof(target));
			return target.color_surface && target.width && target.height;
		}

		__declspec(noinline) std::int32_t submit_viewport(void* device, const viewport_snapshot& saved)
		{
			// QoS 10111A20: EAX=rectangle*, ESI=device, XMM0=MinZ, stack=MaxZ.
			// Returns the actual SetViewport HRESULT. The usual 10385250 wrapper
			// skips this call for identical rectangles even when depth changed.
			const auto function = game::game_offset(0x10111A20);
			const auto* rectangle = &saved.viewport;
			const float near_value = saved.near_value;
			const auto far_bits = std::bit_cast<std::uint32_t>(saved.far_value);
			std::int32_t result;
			__asm
			{
				push esi
				mov esi, device
				mov eax, rectangle
				movss xmm0, near_value
				push far_bits
				call function
				add esp, 4
				mov result, eax
				pop esi
			}
			return result;
		}
	}

	bool capture_viewport(void* state, viewport_snapshot& result)
	{
		static_assert(sizeof(void*) == 4, "QoS viewport adapter requires x86");
		render_target_record target{};
		if (!bound_target(state, target)) return false;
		viewport_snapshot pending{};
		const auto* bytes = static_cast<const unsigned char*>(state);
		std::memcpy(&pending.viewport, bytes + state_viewport_offset, sizeof(pending.viewport));
		std::memcpy(&pending.depth_range_type, bytes + state_depth_range_offset, 12);
		if (!viewport_fits(pending, target.width, target.height)) return false;
		result = pending;
		return true;
	}

	viewport_restore_result restore_viewport(void* state, const viewport_snapshot& saved)
	{
		render_target_record target{};
		if (!bound_target(state, target))
			return {viewport_restore_status::invalid, static_cast<std::int32_t>(0x80070057u)};
		auto* bytes = static_cast<unsigned char*>(state);
		return restore_viewport_transaction(saved, target.width, target.height,
			[bytes](const viewport_snapshot& snapshot)
			{
				return submit_viewport(*reinterpret_cast<void**>(bytes + state_device_offset), snapshot);
			}, [bytes](const viewport_snapshot& snapshot)
			{
				// Do not advertise restored CPU caches when the device refused the call.
				std::memcpy(bytes + state_viewport_offset, &snapshot.viewport, sizeof(snapshot.viewport));
				std::memcpy(bytes + state_depth_range_offset, &snapshot.depth_range_type, 12);
			});
	}
}
