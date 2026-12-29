#include <std_include.hpp>
#include "loader/component_loader.hpp"

#include "component/utils/scheduler.hpp"
#include "game/dvars.hpp"
#include "game/game.hpp"

#include "legends_postfx_execute.hpp"
#include "legends_postfx_frame.hpp"
#include "legends_postfx_map_lease.hpp"

#include <utils/hook.hpp>

// Draws the 007 Legends bloom on maps that bring its materials. The game's own post effects start with the depth
// of field and colour step (1037C200), which leaves the finished scene in render target 23. The bloom reads that
// picture and replaces the game's glow for the frame.
namespace legends_postfx
{
	namespace
	{
		constexpr std::uintptr_t scene_effects_site = 0x1037C9FE;
		constexpr std::uintptr_t scene_effects_address = 0x1037C200;
		constexpr std::uintptr_t resolve_scene_address = 0x103B3410;
		constexpr std::uintptr_t release_device_address = 0x103BD440;
		constexpr std::uintptr_t resolved_scene_image_address = 0x111473E0;
		constexpr std::uintptr_t scene_code_image_address = 0x11055824;
		constexpr std::uintptr_t display_size_address = 0x10E27190;
		constexpr std::uintptr_t device_lost_address = 0x10E27138;
		constexpr std::uintptr_t world_address = 0x10C4A354;
		constexpr std::uintptr_t device_address = 0x11055D64;
		constexpr std::size_t view_glow_enabled_offset = 22404;

		game::dvar_s* r_legends_bloom{};
		utils::hook::detour release_device_hook;
		std::unique_ptr<frame_owner> frame;
		std::atomic_bool failed{};
		std::uintptr_t reported_world{};

		template <typename T>
		T& native(const std::uintptr_t address)
		{
			return *reinterpret_cast<T*>(game::game_offset(address));
		}

		__declspec(noinline) void resolve_scene(const std::uint32_t image)
		{
			// 103B3410 takes the image in EAX.
			const auto function = game::game_offset(resolve_scene_address);
			__asm
			{
				mov ecx, function
				mov eax, image
				call ecx
			}
		}

		void report(const std::uintptr_t world, const bloom_execute_result& result)
		{
			if (reported_world == world) return;
			reported_world = world;
			game::Com_Printf(16, "%s[Legends] Bloom %s (status %d, draws %u, error 0x%08X)\n",
				result.status == bloom_execute_status::submitted ? "^5" : "^3",
				result.status == bloom_execute_status::submitted ? "is drawing" : "is not drawing",
				static_cast<int>(result.status), result.completed_draws, frame->last_error());
		}

		// True when the bloom has replaced the glow of this frame.
		bool draw_bloom()
		{
			const auto world = native<std::uintptr_t>(world_address);
			auto assets = try_acquire_map_bloom(world);
			if (!assets) return false;

			if (!frame) frame = std::make_unique<frame_owner>();
			// Does nothing while the device is already published.
			frame->publish_ready(native<IDirect3DDevice9*>(device_address));

			const auto scene_image = native<std::uint32_t>(resolved_scene_image_address);
			if (!scene_image) return false;
			const auto* const scene = reinterpret_cast<const native::image_record*>(scene_image);
			if (!native<std::uint32_t>(scene_code_image_address))
			{
				resolve_scene(scene_image);
				native<std::uint32_t>(scene_code_image_address) = scene_image;
			}

			const auto* const display = &native<std::uint32_t>(display_size_address);
			bloom_request request{};
			request.display_width = display[0];
			request.display_height = display[1];
			request.scene = {scene->width, scene->height};
			request.window = {0.0f, 0.0f, 1.0f, 1.0f};
			// The converted shaders work on linear colours and write gamma colours themselves.
			request.scene_srgb = true;
			request.target_srgb = {true, true, true, true};
			request.view_groups = assets->get()->settings.groups;

			const auto result = execute_bloom(*frame, request, std::move(*assets));
			report(world, result);

			switch (handoff_after_bloom(result, frame->phase()))
			{
			case bloom_handoff::replaced:
				native<std::uint32_t>(scene_code_image_address) = 0;
				return true;
			case bloom_handoff::native_fallback:
				return false;
			default:
				// The device state is no longer known. Have the game rebuild its device, and stay off.
				failed = true;
				frame->before_native_release();
				native<std::uint8_t>(device_lost_address) = 1;
				game::Com_Printf(16, "^3[Legends] Bloom stopped after an error; the game's own glow is used\n");
				return false;
			}
		}

		void __cdecl scene_effects_stub(std::uint8_t* view)
		{
			reinterpret_cast<void(__cdecl*)(std::uint8_t*)>(game::game_offset(scene_effects_address))(view);

			if (failed || !r_legends_bloom || !r_legends_bloom->current.enabled ||
				native<std::uint8_t>(device_lost_address)) return;
			if (draw_bloom()) view[view_glow_enabled_offset] = 0;
		}

		int release_device_stub()
		{
			// The bloom's own render targets have to be gone before the device is reset or destroyed.
			if (frame) frame->before_native_release();
			return release_device_hook.invoke<int>();
		}
	}

	class stage_component final : public component_interface
	{
	public:
		void post_load() override
		{
			release_device_hook.create(game::game_offset(release_device_address), release_device_stub);
			utils::hook::call(game::game_offset(scene_effects_site), scene_effects_stub);

			scheduler::once([]
			{
				r_legends_bloom = dvars::Dvar_RegisterBool("r_legendsBloom", true,
					"Draw the 007 Legends bloom on maps that were made with it.", game::dvar_flags::saved);
			}, scheduler::main);
		}
	};
}

REGISTER_COMPONENT(legends_postfx::stage_component)
