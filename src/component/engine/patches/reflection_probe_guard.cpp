#include <std_include.hpp>
#include <loader/component_loader.hpp>
#include <game/game.hpp>
#include <utils/hook.hpp>
#include <component/engine/console/console.hpp>

// 103B3A60 copies the world's reflection probe table (world +10C) for the
// renderer. A map built without probes leaves it null, and the first surface
// whose material samples one crashes at 1037F03A. Hand out a table of empty
// probes instead: their texture is null, which Direct3D samples as black.
namespace reflection_probe_guard
{
	namespace
	{
		struct image
		{
			void* unused;
			void* texture; // passed to SetTexture by 10385910
			unsigned char rest[0x78];
		};

		struct probe
		{
			float origin[3];
			image* reflection;
		};

		image empty_image{};
		probe empty_probes[256]{}; // the draw key holds eight bits of index

		__declspec(naked) void load_probes_stub()
		{
			// EAX = world; ECX = table. The caller overwrites the flags next.
			__asm
			{
				mov ecx, dword ptr [eax + 10Ch]
				test ecx, ecx
				jnz done
				mov ecx, offset empty_probes
			done:
				ret
			}
		}
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			const auto site = game::game_offset(0x103B3AF6);
			constexpr unsigned char expected[] = {0x8B, 0x88, 0x0C, 0x01, 0x00, 0x00, 0x89, 0x0D};
			if (std::memcmp(reinterpret_cast<const void*>(site), expected, sizeof(expected)) != 0
				|| *reinterpret_cast<const std::uintptr_t*>(site + 8) != game::game_offset(0x10E29B3C))
			{
				console::warn("[renderer] reflection probe guard skipped: unexpected engine instructions\n");
				return;
			}
			for (auto& entry : empty_probes) entry.reflection = &empty_image;
			utils::hook::nop(site, 6);
			utils::hook::call(site, load_probes_stub);
		}
	};
}

REGISTER_COMPONENT(reflection_probe_guard::component)
