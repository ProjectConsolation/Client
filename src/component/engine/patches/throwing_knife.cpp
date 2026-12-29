#include <std_include.hpp>
#include "loader/component_loader.hpp"

#include "component/engine/console/command.hpp"
#include "component/engine/console/console.hpp"
#include "component/utils/scheduler.hpp"
#include "game/dvars.hpp"
#include "game/game.hpp"

#include <utils/hook.hpp>

#include <array>
#include <cstring>

// Four things the engine gets wrong or has no setting for:
// - The draw of a knife or grenade plays its own clip. The animation script still knew the gun at that moment, so guns
//   with a hold clip played that one with empty hands.
// - A knife in the hand can be put away again: reload, use or a weapon switch while it is held.
// - Kills are listed with the icon of the knife. The game shows a fist for everything that kills by impact.
// - cg_auto_pickup_knife picks up a knife by walking over it. It reaches the server with the player's other settings,
//   where a dvar lists the players that use it for the pickup script in _weapons.gsc.
namespace throwing_knife
{
	constexpr auto knife_name = "throwingknife_mp";

	constexpr std::uintptr_t weapon_defs_address = 0x118DA878;
	constexpr std::uintptr_t predicted_player_address = 0x12A4CDFC;
	constexpr std::uintptr_t keys_address = 0x112825E8;
	constexpr std::uintptr_t tls_index_address = 0x105805DC;
	constexpr std::uintptr_t clients_address = 0x11CA5D8C;
	constexpr std::uintptr_t sv_maxclients_address = 0x112EBEFC;

	constexpr std::uintptr_t before_timers_site = 0x10220632;
	constexpr std::uintptr_t before_timers_address = 0x1021A2B0;
	constexpr std::uintptr_t offhand_check_site = 0x1022065A;
	constexpr std::uintptr_t offhand_check_address = 0x1021ED80;
	constexpr std::uintptr_t start_anim_address = 0x1021D500;
	constexpr std::uintptr_t prepare_offhand_address = 0x1021DA40;
	constexpr std::uintptr_t animated_weapon_address = 0x10214330;
	constexpr std::uintptr_t obituary_site = 0x101A6C5C;
	constexpr std::uintptr_t means_of_death_address = 0x1016E810;
	constexpr std::uintptr_t next_weapon_address = 0x102994C0;
	constexpr std::uintptr_t previous_weapon_address = 0x10299420;

	constexpr auto state_prepare = 19;
	constexpr auto state_hold = 21;
	constexpr auto state_finish = 22; // the gun comes back up when its time is over
	constexpr auto quick_drop_anim = 19;
	constexpr auto quick_drop_time = 0x328;
	constexpr auto offhand_buttons = 0xC000;
	constexpr auto cancel_buttons = 0x8 | 0x10 | 0x20; // use, reload, use or reload
	constexpr auto no_throwback = 1023;
	constexpr auto mod_grenade_splash = 4;

	struct cancel_times
	{
		int cancelled;
		int released;
	};

	// Client prediction runs the same commands again, so both moments are kept as command times.
	static std::array<cancel_times, 64> cancels{};

	static std::uintptr_t native_before_timers{};
	static std::uintptr_t native_offhand_check{};
	static std::uintptr_t native_start_anim{};
	static std::uintptr_t native_means_of_death{};
	static std::uintptr_t native_animated_weapon{};
	static void* native_prepare_offhand{};
	static utils::hook::detour prepare_offhand_hook;
	static utils::hook::detour next_weapon_hook;
	static utils::hook::detour previous_weapon_hook;

	static int& field(std::uint8_t* base, const std::size_t offset)
	{
		return *reinterpret_cast<int*>(base + offset);
	}

	static const std::uint8_t* __cdecl weapon_def(const int weapon)
	{
		return reinterpret_cast<const std::uint8_t* const*>(game::game_offset(weapon_defs_address))[weapon];
	}

	static bool is_knife(const int weapon)
	{
		if (weapon <= 0) return false;
		const auto* const def = weapon_def(weapon);
		const auto* const name = def ? *reinterpret_cast<const char* const*>(def) : nullptr;
		return name && !std::strcmp(name, knife_name);
	}

	static bool holds_knife(std::uint8_t* player)
	{
		const auto state = field(player, 0xF4);
		return (state == state_prepare || state == state_hold) && field(player, 0x58) == no_throwback && is_knife(field(player, 0xEC));
	}

	static cancel_times* times_of(std::uint8_t* player)
	{
		const auto client = static_cast<std::size_t>(field(player, 0xE8));
		return client < cancels.size() ? &cancels[client] : nullptr;
	}

	// The third person pose of the arm, cleared the way the game does it after a throw
	static void clear_arm_pose(std::uint8_t* pm, const int client)
	{
		const auto* const slots = reinterpret_cast<std::uint8_t* const*>(__readfsdword(0x2C));
		const auto* const block = slots[*reinterpret_cast<const int*>(game::game_offset(tls_index_address))];
		const auto* const callbacks = *reinterpret_cast<const std::uint8_t* const*>(block + 0x58);
		if (!callbacks) return;
		const auto handle = (*reinterpret_cast<int(__cdecl* const*)(void*)>(callbacks + 0x27310))(pm);
		auto* const info = (*reinterpret_cast<std::uint8_t*(__cdecl* const*)(int, int)>(callbacks + 0x27300))(handle, client);
		if (info) *reinterpret_cast<std::uint16_t*>(info + 0xFA) = 0;
	}

	// fastcall with two stack arguments that the caller removes
	static __declspec(naked) void __cdecl start_anim(int /*time*/, void* /*player*/, int /*anim*/)
	{
		__asm
		{
			mov ecx, [esp + 4]
			xor edx, edx
			push [esp + 12]
			push [esp + 12]
			call dword ptr [native_start_anim]
			add esp, 8
			ret
		}
	}

	static void __cdecl try_cancel(std::uint8_t* pm)
	{
		auto* const player = *reinterpret_cast<std::uint8_t**>(pm);
		auto* const times = times_of(player);
		if (!times) return;

		const auto time = field(pm, 4);
		const auto buttons = field(pm, 8);
		if (!(buttons & offhand_buttons) && time > times->cancelled && !times->released) times->released = time;

		if (!(buttons & cancel_buttons) || (field(pm, 0x34) & cancel_buttons) || !holds_knife(player)) return;

		*times = {time, 0};
		clear_arm_pose(pm, field(player, 0xE8));
		field(player, 0x48) = 0;
		field(player, 0x54) = 0;
		field(player, 0xF4) = state_finish;
		const auto drop = *reinterpret_cast<const int*>(weapon_def(field(player, 0xEC)) + quick_drop_time);
		start_anim(drop, player, quick_drop_anim);
	}

	static __declspec(naked) void before_timers_stub()
	{
		__asm
		{
			push ecx
			push ecx
			call try_cancel
			add esp, 4
			pop ecx
			jmp dword ptr [native_before_timers]
		}
	}

	// The key that raised the knife is usually still down after a cancel. It has to be released before it works again.
	static void __cdecl offhand_check(std::uint8_t* pm)
	{
		const auto* const times = times_of(*reinterpret_cast<std::uint8_t**>(pm));
		const auto time = field(pm, 4);
		const auto blocked = times && times->cancelled && time >= times->cancelled
			&& !(times->released && time >= times->released);

		auto& buttons = field(pm, 8);
		const auto kept = buttons;
		if (blocked) buttons &= ~offhand_buttons;
		reinterpret_cast<void(__cdecl*)(void*)>(native_offhand_check)(pm);
		buttons = kept;
	}

	// esi: player, one stack argument. The game does the same for the gun when it comes back up (1021D940).
	static __declspec(naked) void prepare_offhand_stub()
	{
		__asm
		{
			pushad
			mov ecx, [esi + 0ECh]
			test ecx, ecx
			jle done
			push ecx
			call weapon_def
			add esp, 4
			test eax, eax
			jz done
			push eax
			mov eax, [esi + 0E8h]
			call dword ptr [native_animated_weapon]
			add esp, 4
		done:
			popad
			jmp dword ptr [native_prepare_offhand]
		}
	}

	static int __cdecl means_of_death(const int weapon, const int means)
	{
		return is_knife(weapon) ? mod_grenade_splash : means;
	}

	// eax: script parameter, ebp: weapon
	static __declspec(naked) void obituary_stub()
	{
		__asm
		{
			call dword ptr [native_means_of_death]
			push eax
			push ebp
			call means_of_death
			add esp, 8
			ret
		}
	}

	// The game ignores a weapon switch while a grenade is in the hand, so it is sent as one press of the reload key.
	static void switch_cancels()
	{
		auto* const player = reinterpret_cast<std::uint8_t*>(game::game_offset(predicted_player_address));
		if (holds_knife(player)) *reinterpret_cast<std::uint8_t*>(game::game_offset(keys_address) + 417) = 1;
	}

	static void __cdecl next_weapon_stub()
	{
		switch_cancels();
		next_weapon_hook.invoke<void>();
	}

	static void __cdecl previous_weapon_stub()
	{
		switch_cancels();
		previous_weapon_hook.invoke<void>();
	}

	static void list_pickup_players()
	{
		constexpr std::size_t client_size = 688916;
		constexpr std::size_t userinfo_offset = 0x644;
		constexpr std::size_t userinfo_size = 0x400;
		constexpr std::string_view setting = "\\cg_auto_pickup_knife\\1";

		static std::string listed;
		std::string players;
		const auto clients = *reinterpret_cast<const std::uintptr_t*>(game::game_offset(clients_address));
		const auto* const running = game::Dvar_FindVar("sv_running");
		const auto* const limit = *reinterpret_cast<game::dvar_s* const*>(game::game_offset(sv_maxclients_address));
		if (clients && running && running->current.enabled && limit)
		{
			for (auto i = 0; i < limit->current.integer; ++i)
			{
				const auto client = clients + i * client_size;
				if (!*reinterpret_cast<const int*>(client)) continue; // free slot
				const auto* const info = reinterpret_cast<const char*>(client + userinfo_offset);
				if (std::string_view(info, strnlen(info, userinfo_size)).find(setting) != std::string_view::npos)
				{
					players += (players.empty() ? "," : "") + std::to_string(i) + ",";
				}
			}
		}

		if (players == listed) return;
		listed = players;
		command::execute("set auto_pickup_knife_players \"" + players + "\"\n");
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			scheduler::once([]
			{
				dvars::Dvar_RegisterBool("cg_auto_pickup_knife", false, "Pick up throwing knives by walking over them",
					game::dvar_flags::saved | game::dvar_flags::user_info);
			}, scheduler::pipeline::main);
			scheduler::loop(list_pickup_players, scheduler::pipeline::main, 250ms);

			if (game::is_call(obituary_site, means_of_death_address))
			{
				native_means_of_death = game::game_offset(means_of_death_address);
				utils::hook::call(game::game_offset(obituary_site), obituary_stub);
			}
			else console::warn("[weapons] throwing knife kill icon skipped: unexpected engine instructions\n");

			constexpr std::uint8_t prepare_bytes[] = {0x51, 0x8B, 0x86, 0xEC, 0x00, 0x00, 0x00, 0x8B, 0x0D};
			constexpr std::uint8_t animated_bytes[] = {0x53, 0x55, 0x8B, 0x6C, 0x24, 0x0C, 0x56, 0x57, 0x8B, 0xBD, 0xC4};
			if (!std::memcmp(reinterpret_cast<void*>(game::game_offset(prepare_offhand_address)), prepare_bytes, sizeof(prepare_bytes))
				&& !std::memcmp(reinterpret_cast<void*>(game::game_offset(animated_weapon_address)), animated_bytes, sizeof(animated_bytes)))
			{
				native_animated_weapon = game::game_offset(animated_weapon_address);
				prepare_offhand_hook.create(game::game_offset(prepare_offhand_address), prepare_offhand_stub);
				native_prepare_offhand = prepare_offhand_hook.get_original();
			}
			else console::warn("[weapons] offhand draw animation skipped: unexpected engine instructions\n");

			constexpr std::uint8_t switch_bytes[] = {0x83, 0x3D};
			if (!game::is_call(before_timers_site, before_timers_address)
				|| !game::is_call(offhand_check_site, offhand_check_address)
				|| std::memcmp(reinterpret_cast<void*>(game::game_offset(next_weapon_address)), switch_bytes, sizeof(switch_bytes))
				|| std::memcmp(reinterpret_cast<void*>(game::game_offset(previous_weapon_address)), switch_bytes, sizeof(switch_bytes)))
			{
				console::warn("[weapons] cancelling the throwing knife skipped: unexpected engine instructions\n");
				return;
			}

			native_before_timers = game::game_offset(before_timers_address);
			native_offhand_check = game::game_offset(offhand_check_address);
			native_start_anim = game::game_offset(start_anim_address);
			utils::hook::call(game::game_offset(before_timers_site), before_timers_stub);
			utils::hook::call(game::game_offset(offhand_check_site), offhand_check);
			next_weapon_hook.create(game::game_offset(next_weapon_address), next_weapon_stub);
			previous_weapon_hook.create(game::game_offset(previous_weapon_address), previous_weapon_stub);
		}

		void pre_destroy() override
		{
			prepare_offhand_hook.clear();
			next_weapon_hook.clear();
			previous_weapon_hook.clear();
		}
	};
}

REGISTER_COMPONENT(throwing_knife::component)
