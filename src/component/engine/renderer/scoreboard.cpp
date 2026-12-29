#include <std_include.hpp>
#include "loader/component_loader.hpp"

#include "component/utils/scheduler.hpp"
#include "game/game.hpp"

// The "scoreboard" menu starts with a dark panel over the whole list. Without it the match stays visible behind the scores.
namespace scoreboard
{
	constexpr std::uintptr_t ui_context_address = 0x113CFC38;
	constexpr auto menus_offset = 0x38;
	constexpr auto menu_count_offset = 0x838;
	constexpr auto item_count_offset = 0xB0;
	constexpr auto items_offset = 0x130;
	constexpr auto style_offset = 0x38;
	constexpr auto back_alpha_offset = 0x80;
	constexpr auto height_offset = 0x28;
	constexpr auto style_filled = 1;

	template <typename T>
	static T& field(void* base, const std::size_t offset)
	{
		return *reinterpret_cast<T*>(static_cast<std::uint8_t*>(base) + offset);
	}

	static void clear_panel()
	{
		auto* const context = reinterpret_cast<void*>(game::game_offset(ui_context_address));
		const auto count = field<int>(context, menu_count_offset);
		for (auto i = 0; i < count; ++i)
		{
			auto* const menu = field<void*>(context, menus_offset + i * sizeof(void*));
			const auto* const name = menu ? field<const char*>(menu, 0) : nullptr;
			if (!name || _stricmp(name, "scoreboard")) continue;

			auto** const items = field<void**>(menu, items_offset);
			if (!items || field<int>(menu, item_count_offset) < 1 || !items[0]) return;
			// The lines and the bar at the top are items of the same kind, but none is this high.
			if (field<int>(items[0], style_offset) == style_filled && field<float>(items[0], height_offset) > 100.0f)
			{
				field<float>(items[0], back_alpha_offset) = 0.0f;
			}
			return;
		}
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			scheduler::loop(clear_panel, scheduler::pipeline::main, 50ms);
		}
	};
}

REGISTER_COMPONENT(scoreboard::component)
