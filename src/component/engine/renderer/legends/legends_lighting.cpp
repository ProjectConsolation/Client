#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"
#include "component/engine/console/console.hpp"
#include "component/utils/scheduler.hpp"
#include "legends_sampler_policy.hpp"
#include "legends_postfx_pass_bridge.hpp"
#include <utils/hook.hpp>
#include <d3d9.h>
#include <array>

namespace legends_lighting
{
	namespace
	{
		utils::hook::detour sampler_hook;
		IDirect3DDevice9* last_device{};
		std::array<sampler_override, 16> overrides{};
		bool reported_failure{};
		sampler_colour_space requested_image_colour(const std::uintptr_t image)
		{
			// GfxImage::name at +32 follows KisakCOD; QoS 103D3610 and the
			// existing image_overrides upload view verify this 36-byte PC layout.
			char name[80]{};
			__try
			{
				if (!image) return sampler_colour_space::native;
				const auto text = *reinterpret_cast<const char* const*>(image + 32);
				if (!text) return sampler_colour_space::native;
				for (std::size_t i = 0; i < sizeof(name); ++i)
				{
					name[i] = text[i];
					if (!name[i])
					{
						bool bundled_world = false;
						if (is_model_lighting_image(name))
						{
							const auto world = *reinterpret_cast<const std::uintptr_t*>(game::game_offset(0x10C4A354));
							if (world)
							{
								const auto world_name = *reinterpret_cast<const char* const*>(world);
								char bounded[80]{};
								if (world_name) for (std::size_t j = 0; j < sizeof(bounded); ++j)
								{
									bounded[j] = world_name[j];
									if (!bounded[j]) { bundled_world = is_bundled_model_lighting_world(bounded); break; }
								}
							}
						}
						return image_colour_space(name, bundled_world);
					}
				}
			}
			__except (EXCEPTION_EXECUTE_HANDLER) { return sampler_colour_space::native; }
			return sampler_colour_space::native;
		}

		void update_lighting_sampler(const unsigned int stage, const std::uintptr_t state,
			const std::uintptr_t image)
		{
			if (stage >= overrides.size() || !state) return;
			// Native R_SetSampler (QoS PC 1.1 10385910) uses state+84 as its
			// device, ESI as sampler index, stack args {state, samplerByte, image}.
			const auto device = *reinterpret_cast<IDirect3DDevice9* const*>(state + 84);
			if (!device) return;
			if (last_device != device)
			{
				last_device = device;
				overrides = {};
			}
			const auto request = requested_image_colour(image);
			auto& slot = overrides[stage];
			if (request == sampler_colour_space::native && !slot.owned) return;
			DWORD current{};
			auto result = device->GetSamplerState(stage, D3DSAMP_SRGBTEXTURE, &current);
			if (SUCCEEDED(result))
			{
				const auto wanted = slot.desired(request, current);
				if (wanted != current)
					result = device->SetSamplerState(stage, D3DSAMP_SRGBTEXTURE, wanted);
				if (SUCCEEDED(result)) slot.committed(request, current);
			}
			if (FAILED(result) && !reported_failure)
			{
				reported_failure = true;
				console::warn("[legends] Sampler color-space bind failed (0x%08X); lighting is unverified\n",
					static_cast<unsigned int>(result));
			}
		}

		void update_sampler(const unsigned int stage, const std::uintptr_t state,
			const std::uintptr_t image)
		{
			update_lighting_sampler(stage, state, image);
			// A pass-local sRGB request wins only after GI bookkeeping has released
			// its earlier override. With no active scope this is a no-op.
			legends_postfx::native::observe_pass_sampler(stage, state, image);
		}

		__declspec(noinline) void* native_sampler()
		{
			// MinHook initializes its trampoline before enabling the detour.
			// Fetch it here rather than publishing a second pointer afterward.
			return sampler_hook.get_original();
		}

		__declspec(naked) void sampler_stub()
		{
			__asm
			{
				// 10385910 reads image+4 unchecked. Converted worlds can bind a
				// missing probe image, so keep the old binding instead. MinHook
				// allows one detour per function: this guard has to live here.
				cmp dword ptr [esp + 12], 0
				je no_image
				// Original inputs are ESI and three stack args, not EAX/ECX/EDX.
				// The cdecl getter preserves ESI and returns the trampoline in EAX.
				call native_sampler
				// Duplicate the three original stack arguments; preserve ESI.
				push [esp + 12]
				push [esp + 12]
				push [esp + 12]
				call eax
				lea esp, [esp + 12]
				pushfd
				pushad
				// pushfd+pushad add 36 bytes. Original args at +4/+12;
				// pushad's saved ESI is +4. Preserve native return EAX/flags.
				mov eax, [esp + 4]
				mov ecx, [esp + 40]
				mov edx, [esp + 48]
				push edx
				push ecx
				push eax
				call update_sampler
				add esp, 12
				popad
				popfd
			no_image:
				ret
			}
		}
	}

	sampler_tracking_snapshot capture_sampler_tracking() noexcept
	{
		return {reinterpret_cast<std::uintptr_t>(last_device), overrides};
	}
	void restore_sampler_tracking(const sampler_tracking_snapshot& saved) noexcept
	{
		last_device = reinterpret_cast<IDirect3DDevice9*>(saved.device);
		overrides = saved.slots;
	}
	void invalidate_sampler_tracking() noexcept
	{
		last_device = nullptr;
		overrides = {};
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			// Explicit Legends compatibility boundary: original GI binding
			// D69850 -> ACA110 enables state11 for request2/flags0. QoS's
			// native compact sampler byte manages filters/addressing, not state11.
			// Tagged images request sRGB; the exact bundled test world also makes
			// its scaled-UNORM model atlas explicitly linear. Native compact sampler
			// bytes cannot express this contract (10111750 has no state11 write).
			// This does not prove the observed dark-character cause or GPU upload.
			// Remove when the material ABI carries a native color-space contract.
			sampler_hook.create(game::game_offset(0x10385910), sampler_stub);
			scheduler::on_shutdown([] { overrides = {}; last_device = nullptr; });
		}

		void pre_destroy() override
		{
			sampler_hook.clear();
		}
	};
}

REGISTER_COMPONENT(legends_lighting::component)
