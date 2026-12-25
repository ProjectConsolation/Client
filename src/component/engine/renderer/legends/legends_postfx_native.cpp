#include <std_include.hpp>
#include "game/game.hpp"
#include "legends_postfx_native.hpp"
#include <cstring>

namespace legends_postfx::native
{
	namespace
	{
		__declspec(noinline) void set_target(void* state, const std::uint32_t target_id)
		{
			// QoS 10388F40: EDI=GfxCmdBufState*, ESI=native target ID.
			// Not a cdecl two-argument function. EAX is undefined on same-ID.
			const auto function = game::game_offset(0x10388F40);
			__asm
			{
				push edi
				push esi
				mov edi, state
				mov esi, target_id
				call function
				pop esi
				pop edi
			}
		}
	}

	bind_result bind_render_target(void* state, void* source, const std::uint32_t target_id)
	{
		static_assert(sizeof(void*) == 4, "QoS renderer binding requires x86");
		if (!state || !source || !supported_target(target_id)) return bind_result::invalid;
		auto* state_bytes = static_cast<unsigned char*>(state);
		auto* source_bytes = static_cast<unsigned char*>(source);
		if (*reinterpret_cast<void**>(state_bytes + state_source_offset) != source ||
			!*reinterpret_cast<void**>(state_bytes + state_device_offset)) return bind_result::invalid;
		const auto current = *reinterpret_cast<const std::uint32_t*>(state_bytes + state_target_offset);
		if (!supported_target(current)) return bind_result::invalid;
		render_target_record target{};
		std::memcpy(&target, reinterpret_cast<const void*>(game::game_offset(0x11147390) +
			target_id * sizeof(render_target_record)), sizeof(target));
		const auto result = preflight(current, target_id, target);
		if (result != bind_result::issued) return result;
		// QoS 10363600 sets these BEFORE the native binding updates viewport
		// caches. KisakCOD R_SetRenderTargetSize corroborates the separation.
		const auto behavior = reinterpret_cast<const std::uint32_t*>(game::game_offset(0x104BA818))[target_id];
		*reinterpret_cast<std::uint32_t*>(source_bytes + source_viewport_behavior_offset) = behavior;
		*reinterpret_cast<std::uint32_t*>(source_bytes + source_target_width_offset) = target.width;
		*reinterpret_cast<std::uint32_t*>(source_bytes + source_target_height_offset) = target.height;
		set_target(state, target_id);
		return bind_result::issued;
	}
}
