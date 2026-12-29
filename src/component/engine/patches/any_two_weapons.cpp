#include <std_include.hpp>
#include "loader/component_loader.hpp"

#include "component/engine/console/console.hpp"
#include "component/utils/scheduler.hpp"
#include "game/dvars.hpp"
#include "game/game.hpp"

#include <utils/hook.hpp>

// The game keeps the held weapons in a bit field, so it has no weapon slots. Picking up a weapon and the use
// hint ("pick up" or "swap") compare how many weapons of its type are held with a limit per type: one primary,
// or two with the perk, and one pistol. Here two weapons of any type fit, and with two of them held the one in
// hand is swapped for the one on the ground.
// Outside of "os" some pistols (P99, Glock 18) also refuse every weapon on the ground while they are held.
namespace any_two_weapons
{
	static_assert(offsetof(game::dvar_s, current) == 0x10);

	constexpr std::uintptr_t weapon_count_of_type_address = 0x1021AB40;
	constexpr std::uintptr_t held_pistol_address = 0x1015950F;
	constexpr std::uintptr_t choose_drop_address = 0x101784D0;
	constexpr std::uintptr_t choose_drop_site = 0x1017A819;
	constexpr std::uintptr_t weapon_defs_address = 0x118DA878;
	constexpr std::uintptr_t weapon_count_address = 0x11A765A4;

	constexpr auto weapon_limit = 2;
	constexpr auto no_room = 999;

	static game::dvar_s* g_any_two_weapons{};
	static utils::hook::detour weapon_count_hook;
	static void* native_weapon_count{};
	static std::uintptr_t native_choose_drop{};

	static int weapon_value(const int weapon, const std::size_t offset)
	{
		const auto* const defs = reinterpret_cast<const std::uint8_t* const*>(game::game_offset(weapon_defs_address));
		return *reinterpret_cast<const int*>(defs[weapon] + offset);
	}

	static bool is_held(const std::uint8_t* player, const int weapon)
	{
		return reinterpret_cast<const std::uint32_t*>(player + 0xD84)[weapon >> 5] >> (weapon & 31) & 1;
	}

	// The types the pickup code limits: primaries (0) and sidearms (4, 5)
	static bool is_gun_type(const int type)
	{
		return type == 0 || type == 4 || type == 5;
	}

	// Same rules as the native count: no phone or bomb, and a silenced pistol counts once with its plain version
	static bool counts(const std::uint8_t* player, const int weapon)
	{
		if (!is_held(player, weapon) || !is_gun_type(weapon_value(weapon, 0xBC))) return false;
		const auto weapon_class = weapon_value(weapon, 0xAC);
		if (weapon_class == 0 || weapon_class == 11 || weapon_class == 12) return false;
		const auto pair = weapon_value(weapon, 0x5B0) ? weapon_value(weapon, 0x520) : 0;
		return !pair || !is_held(player, pair);
	}

	static int last_weapon()
	{
		return *reinterpret_cast<const int*>(game::game_offset(weapon_count_address));
	}

	static int __cdecl count_or_no_room(const std::uint8_t* player)
	{
		auto count = 0;
		for (auto weapon = 1; weapon <= last_weapon(); ++weapon) count += counts(player, weapon);
		return count < weapon_limit ? 0 : no_room;
	}

	// The weapon in hand, or any other gun when that is a grenade or nothing. 0 leaves the choice to the game.
	static int __cdecl choose_drop(const std::uint8_t* player)
	{
		if (!g_any_two_weapons || !g_any_two_weapons->current.enabled) return 0;
		auto held = *reinterpret_cast<const int*>(player + 0xF0);
		if (held > 0 && held <= last_weapon())
		{
			if (weapon_value(held, 0xBC) == 3) held = weapon_value(held, 0xB8); // attached launcher
			if (held > 0 && is_held(player, held) && is_gun_type(weapon_value(held, 0xBC))) return held;
		}
		for (auto weapon = 1; weapon <= last_weapon(); ++weapon)
			if (counts(player, weapon)) return weapon;
		return 0;
	}

	// eax: player state, first stack argument: inventory type
	static __declspec(naked) void weapon_count_stub()
	{
		__asm
		{
			mov ecx, g_any_two_weapons
			test ecx, ecx
			jz native
			cmp byte ptr [ecx + 10h], 0
			je native
			mov ecx, [esp + 4]
			test ecx, ecx
			jz any_type
			cmp ecx, 4
			je any_type
			cmp ecx, 5
			jne native
		any_type:
			push eax
			call count_or_no_room
			add esp, 4
			ret
		native:
			jmp dword ptr [native_weapon_count]
		}
	}

	// eax: weapon on the ground, edi: player state; returns the weapon to drop
	static __declspec(naked) void choose_drop_stub()
	{
		__asm
		{
			push eax
			push edi
			call choose_drop
			add esp, 4
			pop ecx
			test eax, eax
			jnz done
			mov eax, ecx
			jmp dword ptr [native_choose_drop]
		done:
			ret
		}
	}

	// Replaces "cmp [esi + 5B8h], 0" of the pickup test: esi is the held weapon, ebx the one on the ground.
	// The zero flag allows the pickup. eax, ecx and edx are not used behind it.
	static __declspec(naked) void held_pistol_stub()
	{
		__asm
		{
			mov ecx, g_any_two_weapons
			test ecx, ecx
			jz native
			cmp byte ptr [ecx + 10h], 0
			je native
			mov ecx, [ebx + 0BCh]
			test ecx, ecx
			jz done
			cmp ecx, 4
			je done
			cmp ecx, 5
			je done
		native:
			cmp dword ptr [esi + 5B8h], 0
		done:
			ret
		}
	}

	static bool engine_code_matches()
	{
		// push ecx; push ebx; mov ebx, [weapon count]; xor ecx, ecx; push esi; add ebx, 1
		const auto* const code = reinterpret_cast<const std::uint8_t*>(game::game_offset(weapon_count_of_type_address));
		constexpr std::uint8_t head[] = { 0x51, 0x53, 0x8B, 0x1D };
		constexpr std::uint8_t tail[] = { 0x33, 0xC9, 0x56, 0x83, 0xC3, 0x01, 0x8D, 0x71, 0x01 };
		constexpr std::uint8_t held_pistol[] = { 0x83, 0xBE, 0xB8, 0x05, 0x00, 0x00, 0x00, 0x75 };
		return !std::memcmp(reinterpret_cast<const void*>(game::game_offset(held_pistol_address)), held_pistol, sizeof(held_pistol))
			&& !std::memcmp(code, head, sizeof(head)) && !std::memcmp(code + 8, tail, sizeof(tail))
			&& game::is_call(choose_drop_site, choose_drop_address)
			&& game::is_call(0x1015953A, weapon_count_of_type_address)
			&& game::is_call(0x1017A805, weapon_count_of_type_address)
			&& game::is_call(0x1021B80E, weapon_count_of_type_address)
			&& game::is_call(0x102A9683, weapon_count_of_type_address);
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			if (!engine_code_matches())
			{
				console::warn("[weapons] g_anyTwoWeapons skipped: unexpected engine instructions\n");
				return;
			}

			weapon_count_hook.create(game::game_offset(weapon_count_of_type_address), weapon_count_stub);
			native_weapon_count = weapon_count_hook.get<void>();
			utils::hook::call(game::game_offset(held_pistol_address), held_pistol_stub);
			native_choose_drop = game::game_offset(choose_drop_address);
			utils::hook::call(game::game_offset(choose_drop_site), choose_drop_stub);
			utils::hook::nop(game::game_offset(held_pistol_address + 5), 2);

			scheduler::once([]
			{
				g_any_two_weapons = dvars::Dvar_RegisterBool("g_anyTwoWeapons", true,
					"Carry any two weapons, also two primaries, and swap the held one for the one on the ground.",
					game::dvar_flags::replicated);
			}, scheduler::main);
		}
	};
}

REGISTER_COMPONENT(any_two_weapons::component)
