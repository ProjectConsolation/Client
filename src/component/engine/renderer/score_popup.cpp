#include <std_include.hpp>

#include "loader/component_loader.hpp"

#include "component/utils/scheduler.hpp"

#include "game/game.hpp"
#include "game/dvars.hpp"

namespace score_popup
{
	namespace
	{
		// Timing, color and pulse follow CoD4's _rank::updateRankScoreHUD and
		// _hud::fontPulse: 3 server frames up to double size, 5 frames back down.
		constexpr std::uint64_t hold_ms = 1000;
		constexpr std::uint64_t fade_ms = 750;
		constexpr std::uint64_t pulse_in_ms = 150;
		constexpr std::uint64_t pulse_out_ms = 250;
		// The kill and its XP arrive as separate stat updates, in either order.
		constexpr std::uint64_t kill_window_ms = 250;
		constexpr float max_alpha = 0.85f;

		game::dvar_s* ui_score_popup{};
		bool tracking{};
		int last_xp{};
		int last_kills{};
		int pending{};
		int total{};
		std::uint64_t pending_at{};
		std::uint64_t killed_at{};
		std::uint64_t shown_at{};

		template <typename T>
		T read(const std::uintptr_t address)
		{
			return *reinterpret_cast<const T*>(game::game_offset(address));
		}

		// The server sends every statAdd to its owner immediately (CG server command 'M',
		// 1028C860 -> 102402D0), so the local copy of RANKXP follows the match live.
		bool read_stats(int& xp, int& kills)
		{
			if (read<int>(0x111F45F8) != 10 || !read<std::uint8_t>(0x116101C8)) return false;
			// playerStatsTable mappings (names at 10554AB0): 0 is KILLS, 4 is RANKXP.
			const auto read_stat = [](const unsigned mapping, int& value)
			{
				const auto index = read<unsigned>(0x11634E08 + mapping * sizeof(unsigned));
				if (index >= 3498) return false;
				// Stats below 2000 are bytes, the rest are integers.
				value = index < 2000 ? read<std::uint8_t>(0x1160BFB4 + index)
					: read<int>(0x1160A844 + index * sizeof(int));
				return true;
			};
			return read_stat(4, xp) && read_stat(0, kills);
		}

		void draw_text(const char* text, game::Font_s* font, const float x, const float y,
			const float scale, const float alpha)
		{
			float shadow[4] = {0.0f, 0.0f, 0.0f, 0.65f * alpha};
			float color[4] = {1.0f, 1.0f, 0.5f, alpha};
			game::R_AddCmdDrawText(text, 0x7FFFFFFF, font, x + 1.0f, y + 1.0f, scale, scale, 0.0f, shadow, 0);
			game::R_AddCmdDrawText(text, 0x7FFFFFFF, font, x, y, scale, scale, 0.0f, color, 0);
		}

		void draw()
		{
			int xp{};
			int kills{};
			if (!read_stats(xp, kills))
			{
				tracking = false;
				pending = 0;
				killed_at = 0;
				total = 0;
				return;
			}

			const auto now = GetTickCount64();
			if (!tracking)
			{
				tracking = true;
				last_xp = xp;
				last_kills = kills;
			}
			if (xp > last_xp)
			{
				pending = now - pending_at <= kill_window_ms ? pending + xp - last_xp : xp - last_xp;
				pending_at = now;
			}
			if (kills > last_kills) killed_at = now;
			last_xp = xp;
			last_kills = kills;

			// Assists, objectives and match bonuses also give XP, but only kills are shown.
			int gained{};
			if (pending && killed_at && now - killed_at <= kill_window_ms && now - pending_at <= kill_window_ms)
			{
				gained = pending;
				pending = 0;
			}
			if (total && now - shown_at >= hold_ms + fade_ms) total = 0;
			if (gained > 0)
			{
				// Gains within the hold time add up, like rankUpdateTotal.
				total = total && now - shown_at < hold_ms ? total + gained : gained;
				shown_at = now;
			}

			// 12A575A8: InKillcam, see killcam_hud.hpp. Key catcher 0x10: a menu is open.
			if (!total || !ui_score_popup || !ui_score_popup->current.enabled
				|| read<int>(0x12A575A8) || (*game::keyCatchers & 0x10)) return;

			RECT rect{};
			const auto window = *game::main_window;
			if (!window || !GetClientRect(window, &rect) || rect.right <= 0 || rect.bottom <= 0) return;
			auto* font = game::R_RegisterFont("fonts/bigfont");
			if (!font || font->pixelHeight <= 0) font = game::R_RegisterFont("fonts/normalFont");
			if (!font || font->pixelHeight <= 0) return;

			const auto age = now - shown_at;
			const auto alpha = age <= hold_ms ? max_alpha
				: max_alpha * (1.0f - static_cast<float>(age - hold_ms) / static_cast<float>(fade_ms));
			auto pulse = 1.0f;
			if (age < pulse_in_ms)
				pulse += static_cast<float>(age) / static_cast<float>(pulse_in_ms);
			else if (age < pulse_in_ms + pulse_out_ms)
				pulse += 1.0f - static_cast<float>(age - pulse_in_ms) / static_cast<float>(pulse_out_ms);

			// Centered 42 units (of 480) above the middle, a little below CoD4's 60, growing around its own center.
			const auto height = static_cast<float>(rect.bottom);
			const auto scale = height * (24.0f / 480.0f) * pulse / static_cast<float>(font->pixelHeight);
			char text[32]{};
			std::snprintf(text, sizeof(text), "+%d", total);
			const auto width = static_cast<float>(game::R_TextWidth(text, 0x7FFFFFFF, font)) * scale;
			draw_text(text, font, (static_cast<float>(rect.right) - width) * 0.5f,
				height * (0.5f - 42.0f / 480.0f) + static_cast<float>(font->pixelHeight) * scale * 0.5f, scale, alpha);
		}
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			scheduler::once([]()
				{
					ui_score_popup = dvars::Dvar_RegisterBool("ui_scorePopup", true,
						"Show the XP you earn for kills in public matches", game::dvar_flags::saved);
				}, scheduler::pipeline::main);
			scheduler::loop(draw, scheduler::pipeline::renderer);
		}
	};
}

REGISTER_COMPONENT(score_popup::component)
