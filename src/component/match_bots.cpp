#include <std_include.hpp>
#include "loader/component_loader.hpp"

#include "component/engine/console/command.hpp"
#include "component/utils/scheduler.hpp"

#include "game/game.hpp"
#include "game/dvars.hpp"

// Keeps the number of bots chosen in Match Options in the player's own match.
namespace match_bots
{
	namespace
	{
		constexpr int maximum = 11;
		constexpr std::uint32_t client_stride = 688916;
		constexpr std::uint32_t test_client_offset = 0xA6304; // client_t

		game::dvar_s* enabled = nullptr;
		game::dvar_s* count = nullptr;
		int requested = 0; // bots asked for in this match, 0 if none
		int attempts = 0;  // of the original bots, which have to be added again when they are missing

		int integer(const char* name)
		{
			const auto* dvar = game::Dvar_FindVar(name);
			if (!dvar) return 0;
			switch (static_cast<unsigned char>(dvar->type))
			{
			case game::DVAR_TYPE_BOOL: return dvar->current.enabled ? 1 : 0;
			case game::DVAR_TYPE_INT: return dvar->current.integer;
			case game::DVAR_TYPE_STRING: return dvar->current.string ? std::atoi(dvar->current.string) : 0;
			default: return 0;
			}
		}

		// The player's own match with the map loaded. Public Steam matches never get these bots.
		bool in_own_match()
		{
			return integer("sv_running") && !integer("csl_public_match")
				&& *reinterpret_cast<const int*>(game::game_offset(0x111F45F8)) == 10;
		}

		int present_bots()
		{
			const auto* clients = *reinterpret_cast<const std::uint8_t* const*>(game::game_offset(0x11CA5D8C));
			if (!clients) return 0;
			int bots = 0;
			for (int i = 0; i < integer("sv_maxclients"); ++i)
			{
				const auto* client = clients + i * client_stride;
				if (*reinterpret_cast<const int*>(client) && *reinterpret_cast<const int*>(client + test_client_offset)) ++bots;
			}
			return bots;
		}

		void update()
		{
			if (!enabled || !count) return;
			const bool new_ai = integer("bots_ai") != 0;
			const bool playing = in_own_match();
			const int wanted = playing && enabled->current.enabled
				? std::clamp(count->current.integer, 0, std::max(0, integer("sv_maxclients") - 1)) : 0;

			if (wanted != requested)
			{
				// While a map loads the bots of the last one are kept.
				if (!playing && integer("sv_running")) return;
				requested = wanted;
				attempts = 0;
				// The newer bots keep a number themselves: replace it instead of adding to it.
				if (new_ai)
				{
					command::execute(wanted ? "addbot 0; addbot " + std::to_string(wanted) : "addbot 0");
					return;
				}
			}
			if (new_ai || !requested || attempts >= 3) return;

			const int missing = requested - present_bots();
			if (missing <= 0) { attempts = 0; return; }
			++attempts;
			command::execute("addbot " + std::to_string(missing));
		}
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			scheduler::once([]
			{
				enabled = dvars::Dvar_RegisterBool("csl_bots", 0, "Add bots to your own matches (Match Options)", game::dvar_flags::saved);
				count = dvars::Dvar_RegisterInt("csl_bots_count", "Number of bots in your own matches when csl_bots is on", 5, 1, maximum, game::dvar_flags::saved);
			}, scheduler::main);
			scheduler::loop(update, scheduler::main, 2s);
		}
	};
}

REGISTER_COMPONENT(match_bots::component)
