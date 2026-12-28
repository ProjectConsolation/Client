#pragma once

#include <Windows.h>

#include <algorithm>
#include <cstdint>
#include <iterator>

// Every address in this project is one of the English/French jb_mp_s.dll 1.1 at its preferred base.
// The Russian 1.1 was compiled three and a half hours later from the same source, but its functions and
// variables lie elsewhere. The table gives the distance for each part of the image. Structures, calling
// conventions and the instructions at all patched places are the same.
namespace game::offsets
{
	constexpr std::uintptr_t image_base = 0x10000000;

	// The table is only right for this exact file
	constexpr DWORD russian_timestamp = 0x48F67BBA; // 2008-10-15 23:24:42 UTC
	constexpr DWORD russian_image_size = 0x2F41000;

	// "multiplayer" in .rdata, which tells 1.1 from 1.0
	constexpr std::uint32_t multiplayer_marker_rva = 0x0050502C;
	constexpr std::uint32_t russian_multiplayer_marker_rva = 0x0050648C;

	struct region
	{
		std::uint32_t begin;
		std::int32_t shift;
	};

	inline constexpr region russian_regions[]
	{
#include "russian_offsets.inl"
	};

	constexpr std::uintptr_t to_russian(const std::uintptr_t address)
	{
		const auto* const next = std::upper_bound(std::begin(russian_regions), std::end(russian_regions), address,
			[](const std::uintptr_t value, const region& entry) { return value < entry.begin; });
		return next == std::begin(russian_regions) ? address : address + std::prev(next)->shift;
	}

	static_assert(std::is_sorted(std::begin(russian_regions), std::end(russian_regions),
		[](const region& a, const region& b) { return a.begin < b.begin; }));
	static_assert(to_russian(image_base) == image_base);
	static_assert(to_russian(image_base + multiplayer_marker_rva) == image_base + russian_multiplayer_marker_rva);

	inline bool is_russian(const HMODULE module)
	{
		if (!module) return false;
		const auto* const base = reinterpret_cast<const std::uint8_t*>(module);
		const auto* const nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(
			base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
		return nt->FileHeader.TimeDateStamp == russian_timestamp
			&& nt->OptionalHeader.SizeOfImage == russian_image_size;
	}

	inline std::uintptr_t resolve(const std::uintptr_t address, const HMODULE module, const bool russian)
	{
		return (russian ? to_russian(address) : address) - image_base + reinterpret_cast<std::uintptr_t>(module);
	}
}
