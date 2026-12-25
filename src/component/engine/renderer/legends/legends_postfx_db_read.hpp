#pragma once
#include <cstdint>
#include <limits>
#include <optional>

namespace legends_postfx
{
	// Bounded compatibility operation derived from QoS PC 1010E840/1010E740,
	// NOT a restored native try-lock API or KisakCOD's different lock layout.
	// Native owner is an aligned 64-bit word, readers are a LONG at +8. Readers
	// briefly claim owner=threadId|0x40000000 while incrementing, then clear it;
	// a writer reserves owner and waits for readers to reach zero. Never treat
	// recursive writer ownership as permission to render partially linked data.
	template <typename Atomics>
	std::optional<std::uintptr_t> try_asset_read(Atomics& atomics, std::uintptr_t lock, std::uint64_t owner) noexcept
	{
		static_assert(noexcept(atomics.compare_owner(lock, owner, 0)) &&
			noexcept(atomics.increment_read(lock)) && noexcept(atomics.decrement_read(lock)));
		if (!lock || lock % 8 || lock > (std::numeric_limits<std::uintptr_t>::max)() - 12 ||
			owner > UINT32_MAX || !(owner & 0x40000000u)) return {};
		if (atomics.compare_owner(lock, owner, 0) != 0) return {};
		const auto counter = lock + 8;
		const auto count = atomics.increment_read(counter);
		const auto released = atomics.compare_owner(lock, 0, owner) == owner;
		if (count <= 0 || !released)
		{
			atomics.decrement_read(counter);
			return {};
		}
		return counter;
	}
}
