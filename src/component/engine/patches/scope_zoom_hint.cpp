#include <std_include.hpp>
#include "loader/component_loader.hpp"

#include "component/engine/console/console.hpp"
#include "game/game.hpp"

#include <utils/hook.hpp>

// The "zoom in" hint is drawn for every weapon with a scope overlay, also when the scope has a single zoom.
namespace scope_zoom_hint
{
	constexpr std::uintptr_t hint_site = 0x102A974C;
	constexpr std::uintptr_t can_zoom_address = 0x101FE0E0;

	static const void* const* weapon_defs{};
	static std::uintptr_t native_can_zoom{};

	// ecx: player state. The caller only expects eax to change.
	static __declspec(naked) void can_zoom_stub()
	{
		__asm
		{
			test dword ptr [ecx + 10h], 2
			mov eax, [ecx + 0ECh]
			jnz found
			mov eax, [ecx + 0F0h]
		found:
			push edx
			mov edx, weapon_defs
			mov eax, [edx + eax * 4]
			pop edx
			cmp dword ptr [eax + 3ECh], 0 // second zoom step
			jne native
			cmp dword ptr [eax + 3F0h], 0 // third zoom step
			jne native
			xor eax, eax
			ret
		native:
			jmp dword ptr [native_can_zoom]
		}
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			if (!game::is_call(hint_site, can_zoom_address))
			{
				console::warn("[weapons] scope zoom hint patch skipped: unexpected engine instructions\n");
				return;
			}

			weapon_defs = reinterpret_cast<const void* const*>(game::game_offset(0x118DA878));
			native_can_zoom = game::game_offset(can_zoom_address);
			utils::hook::call(game::game_offset(hint_site), can_zoom_stub);
		}
	};
}

REGISTER_COMPONENT(scope_zoom_hint::component)
