#include <std_include.hpp>
#include <loader/component_loader.hpp>
#include <game/game.hpp>
#include <utils/hook.hpp>
#include <component/engine/console/console.hpp>

// QoS keeps separate movement animations for first person (IDLEFIRSTPERS) and
// third person (IDLE). PM_Footsteps converts one to the other with 101DC3B0,
// except in 101E4060: with no movement key held and less than 120 units/s left,
// it plays the third-person idle. The arms jump to the shared foregrip pose for
// that moment and then back, which shows on any weapon held differently.
namespace first_person_idle
{
	namespace
	{
		std::uintptr_t play_movement{};   // 102177D0: EAX = ps, stack = movement, body part
		std::uintptr_t first_person_of{}; // 101DC3B0: EAX = movement, clobbers ECX
		std::uintptr_t tls_index{};       // 105805DC

		__declspec(naked) void play_idle_stub()
		{
			__asm
			{
				push eax
				push ecx
				push edx
				// Same test as 101E4B1E: the server keeps the third-person set.
				mov eax, dword ptr fs:[2Ch]
				mov ecx, tls_index
				mov ecx, dword ptr [ecx]
				mov edx, dword ptr [eax + ecx * 4]
				mov eax, dword ptr [edx + 58h]
				cmp byte ptr [eax + 272D8h], 0
				jne play
				mov eax, dword ptr [esp + 10h]
				call dword ptr [first_person_of]
				mov dword ptr [esp + 10h], eax
			play:
				pop edx
				pop ecx
				pop eax
				jmp dword ptr [play_movement]
			}
		}
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			constexpr std::uintptr_t calls[] = {0x101E40B1, 0x101E40C7, 0x101E40D4, 0x101E4126, 0x101E4133};
			play_movement = game::game_offset(0x102177D0);
			first_person_of = game::game_offset(0x101DC3B0);
			tls_index = game::game_offset(0x105805DC);

			for (const auto call : calls)
			{
				const auto site = game::game_offset(call);
				if (*reinterpret_cast<const unsigned char*>(site) != 0xE8
					|| site + 5 + *reinterpret_cast<const std::int32_t*>(site + 1) != play_movement)
				{
					console::warn("[movement] first-person idle fix skipped: unexpected engine instructions\n");
					return;
				}
			}
			for (const auto call : calls) utils::hook::call(game::game_offset(call), play_idle_stub);
		}
	};
}

REGISTER_COMPONENT(first_person_idle::component)
