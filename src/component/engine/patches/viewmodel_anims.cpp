#include <std_include.hpp>
#include "loader/component_loader.hpp"

#include "component/engine/console/console.hpp"
#include "game/game.hpp"

#include <utils/hook.hpp>

#include <cstring>

// The arms in first person belong to the body of the player. It blends every bone from one clip to the next, and the
// rifle hangs from the right hand. A reload that interrupts the bolt of the M40A3 moves that hand back to the grip,
// which swung the muzzle by almost five inches during the blend, while the two poses are one or two inches apart.
// That one change is therefore made at once.
namespace viewmodel_anims
{
	constexpr std::uintptr_t set_animation_address = 0x102162A0;
	constexpr std::uintptr_t tls_index_address = 0x105805DC;

	constexpr auto tls_animations_offset = 0x58;
	constexpr auto animation_size = 104;
	constexpr auto blend_time_offset = 64; // 0: the engine picks a time
	constexpr auto current_animation_offset = 16;
	constexpr auto restart_bit = 0x200;
	constexpr auto shortest_blend = 1;

	static utils::hook::detour set_animation_hook;
	static void* set_animation_original{};

	static char* animation(const int index)
	{
		const auto* const slots = reinterpret_cast<char* const*>(__readfsdword(0x2C));
		const auto* const block = slots[*reinterpret_cast<const int*>(game::game_offset(tls_index_address))];
		auto* const animations = *reinterpret_cast<char* const*>(block + tls_animations_offset);
		const auto number = index & ~restart_bit;
		return animations && number > 0 ? animations + number * animation_size : nullptr;
	}

	static bool starts_with(const char* name, const std::string_view start)
	{
		return !std::strncmp(name, start.data(), start.size());
	}

	static void __cdecl before_animation(const char* part, const int next)
	{
		auto* const clip = animation(next);
		if (!clip || !starts_with(clip, "m40a3_reload_")) return;

		const auto* const previous = animation(*reinterpret_cast<const int*>(part + current_animation_offset));
		const auto from_bolt = previous && (starts_with(previous, "m40a3_rechamber") || starts_with(previous, "m40a3_ads_rechamber"));
		*reinterpret_cast<int*>(clip + blend_time_offset) = from_bolt ? shortest_blend : 0;
	}

	// esi: body part, stack: client, player, new animation, entity
	static __declspec(naked) void set_animation_stub()
	{
		__asm
		{
			pushad
			push [esp + 2Ch]
			push esi
			call before_animation
			add esp, 8
			popad
			jmp dword ptr [set_animation_original]
		}
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			constexpr std::uint8_t expected[] = {0x83, 0xEC, 0x30, 0x8B, 0x0D}; // then an address that is relocated
			const auto address = game::game_offset(set_animation_address);
			if (std::memcmp(reinterpret_cast<const void*>(address), expected, sizeof(expected)))
			{
				console::warn("[weapons] M40A3 reload blend skipped: unexpected engine instructions\n");
				return;
			}

			set_animation_hook.create(address, set_animation_stub);
			set_animation_original = set_animation_hook.get_original();
		}

		void pre_destroy() override
		{
			set_animation_hook.clear();
		}
	};
}

REGISTER_COMPONENT(viewmodel_anims::component)
