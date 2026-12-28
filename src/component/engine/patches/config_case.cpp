#include <std_include.hpp>
#include "loader/component_loader.hpp"

#include "game/game.hpp"

#include <utils/hook.hpp>

// Cmd_ExecFromDisk checks every line of a .cfg file for commands it must not run (103F4BD0). That check
// turned the line itself into lower case, so "seta name" and "seta clanName" lost their capitals.
namespace config_case
{
	namespace
	{
		utils::hook::detour line_allowed_hook;

		char __cdecl line_allowed_stub(char* line)
		{
			std::string copy(line);
			return line_allowed_hook.invoke<char>(copy.data());
		}
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			const auto line_allowed = game::game_offset(0x103F4BD0);
			constexpr std::uint8_t expected[]{ 0x53, 0x8B, 0x5C, 0x24, 0x08, 0x8B, 0xC3, 0x56, 0x8D, 0x50, 0x01 };
			if (!std::memcmp(reinterpret_cast<const void*>(line_allowed), expected, sizeof(expected)))
				line_allowed_hook.create(line_allowed, line_allowed_stub);
		}
	};
}

REGISTER_COMPONENT(config_case::component)
