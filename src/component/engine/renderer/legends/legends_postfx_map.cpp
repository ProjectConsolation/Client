#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include "game/game.hpp"
#include "legends_postfx_map.hpp"
#include "legends_postfx_map_lease.hpp"
#include "legends_postfx_db_read.hpp"
#include "legends_sampler_policy.hpp"
#include <utils/hook.hpp>

namespace legends_postfx
{
	namespace
	{
		SRWLOCK state_lock = SRWLOCK_INIT;
		map_asset_state map_state;
		native_map_access map_access;
		utils::hook::detour world_hook, unload_hook, shutdown_world_hook, recovery_hook;
		struct state_guard
		{
			state_guard() noexcept { AcquireSRWLockExclusive(&state_lock); }
			~state_guard() { ReleaseSRWLockExclusive(&state_lock); }
		};

		__declspec(noinline) void* native_world() { return world_hook.get_original(); }
		void after_world_loaded(const char* name) noexcept
		{
			try
			{
				if (!name || std::string_view(name) != bloom_test_world) return;
				// R_LoadWorld has completed the native type17 lookup, world buffer
				// creation, sun/model-light reset and BSP image setup. The requested
				// world must actually be the one it installed, not merely mapname.
				const auto world = *reinterpret_cast<const std::uintptr_t*>(game::game_offset(0x10C4A354));
				if (!world || !*reinterpret_cast<const char* const*>(world) ||
					std::string_view(*reinterpret_cast<const char* const*>(world)) != bloom_test_world) return;
				map_asset_ticket ticket;
				{ const state_guard lock; ticket = map_state.begin(bloom_test_world, world); }
				// Do not hold state_lock across native enumeration: DB workers notify
				// invalidation while holding their writer lock. Each callback reads
				// or copies under the DB read lock; generation rejects mixed scans.
				auto loaded = load_bundled_bloom_assets(bloom_test_map);
				bool published = false;
				{
					const state_guard lock;
					if (loaded.value && world == *reinterpret_cast<const std::uintptr_t*>(game::game_offset(0x10C4A354)))
						published = map_state.publish(ticket, std::move(*loaded.value));
				}
				game::Com_Printf(16, published
					? "^5[Legends] Bundled bloom assets ready; drawing remains disabled pending render-stage integration\n"
					: "^3[Legends] Bundled bloom assets unavailable or changed during load (status=%d); native rendering retained\n",
					static_cast<int>(loaded.status));
			}
			catch (...)
			{
				invalidate_map_bloom();
				game::Com_Printf(16, "^3[Legends] Bundled bloom inspection failed; native rendering retained\n");
			}
		}

#include "legends_postfx_world_stub.inl"
		__declspec(noinline) void* native_recovery() { return recovery_hook.get_original(); }
		void before_device_recovery() noexcept
		{
			invalidate_map_bloom();
			// Reset can retain the same IDirect3DDevice9 pointer while replacing
			// sampler state. Old override ownership must not cross that boundary.
			// Pure CPU bookkeeping; no D3D state calls during device loss.
			legends_lighting::invalidate_sampler_tracking();
		}
		void after_device_recovery(const std::uint32_t native_return) noexcept
		{
			if (!native_recovery_complete(native_return)) return;
			// Recovery 103BDE40 invokes 10443100 (release) / 104430D0 (reload),
			// NOT 104436D0. Wait until it also rebuilds model buffers, flushes
			// commands and relinquishes its recovery critical section. Its DB
			// lookup-wait caller 103E20B8 holds no native DB read/write lock here.
			const auto world = *reinterpret_cast<const std::uintptr_t*>(game::game_offset(0x10C4A354));
			if (world) after_world_loaded(*reinterpret_cast<const char* const*>(world));
		}

#include "legends_postfx_recovery_stub.inl"

		int unload_zone(const int zone, const char create_defaults)
		{
			// QoS 103E0390 is shared by ordinary retirement, unload-all and
			// load-error cleanup. Called under the native writer lock; never look
			// up assets or call into graphics here. Clear BEFORE header replacement.
			invalidate_map_bloom();
			return unload_hook.invoke<int>(zone, create_defaults);
		}
		void shutdown_world()
		{
			// QoS 10443100 releases world vertex/layer buffers; world pointer may
			// remain nonnull until its caller clears it. Do not rely on polling it.
			invalidate_map_bloom();
			shutdown_world_hook.invoke<void>();
		}
	}

	void invalidate_map_bloom() noexcept
	{
		const state_guard lock;
		map_state.invalidate();
	}

	std::optional<std::uintptr_t> native_map_access::try_db() noexcept
	{
		struct atomics
		{
			std::uint64_t compare_owner(std::uintptr_t lock, std::uint64_t value, std::uint64_t expected) const noexcept
			{
				return static_cast<std::uint64_t>(InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(lock),
					static_cast<LONG64>(value), static_cast<LONG64>(expected)));
			}
			std::int32_t increment_read(std::uintptr_t counter) const noexcept
			{ return InterlockedIncrement(reinterpret_cast<volatile LONG*>(counter)); }
			void decrement_read(std::uintptr_t counter) const noexcept
			{ InterlockedDecrement(reinterpret_cast<volatile LONG*>(counter)); }
		} operations;
		static_assert(sizeof(LONG) == 4 && sizeof(LONG64) == 8);
		// Native DB_EnumXAssets_FastFile 103DFCA0 releases this same +8 counter.
		// The lock allocation is stable across map loads for this DB lifetime.
		const auto lock = *reinterpret_cast<const std::uintptr_t*>(game::game_offset(0x10562508));
		return try_asset_read(operations, lock, std::uint64_t(GetCurrentThreadId() | 0x40000000u));
	}
	bool native_map_access::try_state() noexcept { return TryAcquireSRWLockExclusive(&state_lock) != 0; }
	std::optional<bloom_render_assets> native_map_access::snapshot(std::uintptr_t world) noexcept
	{
		if (world != *reinterpret_cast<const std::uintptr_t*>(game::game_offset(0x10C4A354))) return {};
		const auto* assets = map_state.peek(world);
		if (!assets) return {};
		return bloom_render_assets{world, assets->settings.settings, assets->materials};
	}
	void native_map_access::end_state() noexcept { ReleaseSRWLockExclusive(&state_lock); }
	void native_map_access::end_db(std::uintptr_t counter) noexcept
	{ InterlockedDecrement(reinterpret_cast<volatile LONG*>(counter)); }
	std::optional<map_bloom_lease> try_acquire_map_bloom(std::uintptr_t world) noexcept
	{
		return map_bloom_lease::acquire(map_access, world);
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			// Temporary QoS PC 1.1 observation boundary, not a postfx replacement.
			// KisakCOD R_LoadWorld / R_ReleaseWorld / DB_UnloadXZone provide the
			// comparative ownership model; addresses/ABI are verified from QoS.
			// Remove when the zone framework exposes verified lifecycle events.
			world_hook.create(game::game_offset(0x104436D0), world_stub);
			unload_hook.create(game::game_offset(0x103E0390), unload_zone);
			shutdown_world_hook.create(game::game_offset(0x10443100), shutdown_world);
			recovery_hook.create(game::game_offset(0x103BDE40), recovery_stub);
		}
		void pre_destroy() override
		{
			invalidate_map_bloom();
			recovery_hook.clear(); world_hook.clear(); unload_hook.clear(); shutdown_world_hook.clear();
		}
	};
}

REGISTER_COMPONENT(legends_postfx::component)
