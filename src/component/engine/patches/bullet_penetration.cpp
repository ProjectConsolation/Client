#include <std_include.hpp>
#include <loader/component_loader.hpp>
#include <game/game.hpp>
#include <utils/hook.hpp>
#include <component/engine/console/console.hpp>

// Quantum of Solace kept CoD4's Bullet_FirePenetrate and loads its table of
// penetration depths (info/bullet_penetration_mp), but both copies of the loop
// use a constant depth of 1.0 where CoD4 looks the surface up. Every surface,
// players included, then uses up the whole bullet. Put the lookup back in the
// server loop (10158040, damage) and the client loop (1029C450, effects).
namespace bullet_penetration
{
	namespace
	{
		constexpr std::uint32_t surf_nopenetrate = 0x100;
		constexpr std::uint32_t surface_type_count = 30;
		constexpr std::uint32_t penetrate_type_count = 4;
		constexpr std::uint32_t perk_bullet_penetration = 0x800000;

		struct trace
		{
			float fraction;
			float normal[3];
			std::uint32_t surface_flags;
			std::uint32_t contents;
			const char* material;
			std::uint32_t hit_type; // zero when nothing was hit
		};
		static_assert(offsetof(trace, surface_flags) == 16 && offsetof(trace, hit_type) == 28);

		// Offsets from ESP inside the two loops.
		struct frame_layout
		{
			std::size_t max_depth;
			std::size_t iteration;
			std::size_t entry_trace;
			std::size_t exit_trace;
			std::size_t weapon;
		};
		constexpr frame_layout server_frame{0x28, 0x30, 0x38, 0x78, 0x11C};
		constexpr frame_layout client_frame{0x18, 0x2C, 0x30, 0x78, 0x118};

		// Surface the bullet last entered. Untyped surfaces inherit it, as in CoD4.
		std::uint32_t server_surface{};
		std::uint32_t client_surface{};

		std::uintptr_t server_entry_continue{};
		std::uintptr_t server_exit_continue{};
		std::uintptr_t server_stop{};
		std::uintptr_t client_entry_continue{};
		std::uintptr_t client_exit_continue{};
		std::uintptr_t client_stop{};

		template <typename T>
		T& at(const std::uintptr_t base, const std::size_t offset)
		{
			return *reinterpret_cast<T*>(base + offset);
		}

		std::uint32_t resolve_surface(const trace& hit, const std::uint32_t last_surface)
		{
			if (!hit.hit_type || hit.surface_flags & surf_nopenetrate) return 0;
			const auto type = hit.surface_flags >> 20 & 0x1F;
			return type ? type : last_surface;
		}

		float penetration_depth(const std::uintptr_t weapon, const std::uint32_t surface, const bool has_perk)
		{
			const auto type = at<std::uint32_t>(weapon, 176);
			if (!surface || surface >= surface_type_count || !type || type >= penetrate_type_count) return 0.0f;

			const auto* table = reinterpret_cast<const float*>(game::game_offset(0x118DB480));
			auto depth = table[type * surface_type_count + surface];
			if (has_perk)
			{
				const auto multiplier = *reinterpret_cast<const std::uintptr_t*>(game::game_offset(0x118ECBCC));
				depth *= at<float>(multiplier, 16);
			}
			return depth;
		}

		bool enter_surface(const std::uintptr_t frame, const frame_layout& layout, std::uint32_t& surface,
			const bool has_perk)
		{
			const auto last = at<int>(frame, layout.iteration) ? surface : 0;
			surface = resolve_surface(at<trace>(frame, layout.entry_trace), last);
			const auto depth = penetration_depth(at<std::uintptr_t>(frame, layout.weapon), surface, has_perk);
			at<float>(frame, layout.max_depth) = depth;
			return depth > 0.0f;
		}

		// The entry trace already holds the next hit here, the exit trace the one
		// back towards the shooter. The shallower side of the wall decides.
		bool leave_surface(const std::uintptr_t frame, const frame_layout& layout, const std::uint32_t surface,
			const bool has_perk)
		{
			const auto next = resolve_surface(at<trace>(frame, layout.entry_trace), surface);
			const auto exit = resolve_surface(at<trace>(frame, layout.exit_trace), next);
			const auto depth = std::min(at<float>(frame, layout.max_depth),
				penetration_depth(at<std::uintptr_t>(frame, layout.weapon), exit, has_perk));
			at<float>(frame, layout.max_depth) = depth;
			return depth > 0.0f;
		}

		bool server_has_perk(const std::uintptr_t attacker)
		{
			const auto client = at<std::uintptr_t>(attacker, 388);
			return client && at<std::uint32_t>(client, 4288) & perk_bullet_penetration;
		}

		bool client_has_perk(const std::uintptr_t attacker)
		{
			if (at<int>(attacker, 228) != 1) return false;
			const auto cg = *reinterpret_cast<const std::uintptr_t*>(game::game_offset(0x129FE8E4));
			// mov ecx, [edx+eax+disp32]: read the offset back, since the client array can be moved
			const auto perks = at<std::uint32_t>(game::game_offset(0x1029C5C7), 3);
			return at<std::uint32_t>(cg + 176 * at<int>(attacker, 384), perks) & perk_bullet_penetration;
		}

		bool __cdecl server_enter(const std::uintptr_t frame, const std::uintptr_t attacker)
		{
			return enter_surface(frame, server_frame, server_surface, server_has_perk(attacker));
		}

		bool __cdecl server_leave(const std::uintptr_t frame, const std::uintptr_t attacker)
		{
			return leave_surface(frame, server_frame, server_surface, server_has_perk(attacker));
		}

		bool __cdecl client_enter(const std::uintptr_t frame, const std::uintptr_t attacker)
		{
			return enter_surface(frame, client_frame, client_surface, client_has_perk(attacker));
		}

		bool __cdecl client_leave(const std::uintptr_t frame, const std::uintptr_t attacker)
		{
			return leave_surface(frame, client_frame, client_surface, client_has_perk(attacker));
		}

		// XMM0 holds the distance travelled through the surface at the exit sites.
		// POPAD, MOVSS and LEA leave the flags of TEST alone.
#define PENETRATION_STUB(name, attacker, function, resume, stop) \
		__declspec(naked) void name() \
		{ \
			__asm pushad \
			__asm lea eax, [esp + 20h] \
			__asm sub esp, 0Ch \
			__asm movss dword ptr [esp], xmm0 \
			__asm movss dword ptr [esp + 4], xmm2 \
			__asm movss dword ptr [esp + 8], xmm3 \
			__asm push attacker \
			__asm push eax \
			__asm call function \
			__asm add esp, 8 \
			__asm test al, al \
			__asm movss xmm0, dword ptr [esp] \
			__asm movss xmm2, dword ptr [esp + 4] \
			__asm movss xmm3, dword ptr [esp + 8] \
			__asm lea esp, [esp + 0Ch] \
			__asm popad \
			__asm jz finished \
			__asm jmp dword ptr [resume] \
			__asm finished: \
			__asm jmp dword ptr [stop] \
		}

		PENETRATION_STUB(server_entry_stub, ebx, server_enter, server_entry_continue, server_stop)
		PENETRATION_STUB(server_exit_stub, ebx, server_leave, server_exit_continue, server_stop)
		PENETRATION_STUB(client_entry_stub, ebp, client_enter, client_entry_continue, client_stop)
		PENETRATION_STUB(client_exit_stub, ebp, client_leave, client_exit_continue, client_stop)
#undef PENETRATION_STUB

		struct patch_site
		{
			std::uintptr_t begin;
			std::array<unsigned char, 15> expected;
			void (*stub)();
		};
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			const patch_site sites[] = {
				{0x101580B7, {0x8B, 0x83, 0x84, 0x01, 0x00, 0x00, 0x85, 0xC0, 0xF3, 0x0F, 0x11, 0x5C, 0x24, 0x28, 0x74}, server_entry_stub},
				{0x101584FA, {0x8B, 0x83, 0x84, 0x01, 0x00, 0x00, 0x85, 0xC0, 0x74, 0x42, 0x8B, 0x90, 0xC0, 0x10, 0x00}, server_exit_stub},
				{0x1029C59F, {0x83, 0xBD, 0xE4, 0x00, 0x00, 0x00, 0x01, 0xF3, 0x0F, 0x10, 0x05}, client_entry_stub},
				{0x1029CA41, {0x83, 0xBD, 0xE4, 0x00, 0x00, 0x00, 0x01, 0x75, 0x55, 0x8B, 0x85, 0x80, 0x01, 0x00, 0x00}, client_exit_stub},
			};

			for (const auto& site : sites)
			{
				// The last four bytes of the third site are a relocated address.
				const auto length = site.begin == 0x1029C59F ? std::size_t{11} : site.expected.size();
				if (std::memcmp(reinterpret_cast<const void*>(game::game_offset(site.begin)), site.expected.data(), length) != 0)
				{
					console::warn("[weapons] bullet penetration patch skipped: unexpected engine instructions\n");
					return;
				}
			}

			server_entry_continue = game::game_offset(0x101580F1);
			server_exit_continue = game::game_offset(0x1015856C);
			server_stop = game::game_offset(0x101586E8);
			client_entry_continue = game::game_offset(0x1029C5F3);
			client_exit_continue = game::game_offset(0x1029CAC5);
			client_stop = game::game_offset(0x1029CC7C);

			// Only the jump is written. The skipped instructions must stay as they are: components
			// that relocate engine arrays look for their operands and fail when they are gone.
			for (const auto& site : sites)
			{
				utils::hook::jump(game::game_offset(site.begin), site.stub);
			}
		}
	};
}

REGISTER_COMPONENT(bullet_penetration::component)
