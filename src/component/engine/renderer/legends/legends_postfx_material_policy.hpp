#pragma once
#include "legends_postfx_quad.hpp"
#include <span>

namespace legends_postfx::native
{
	// Fixed-width local view adapted from OpenAssetTools QoS_Assets.h and
	// KisakCOD r_material.h. QoS 103817B0/103810D0 verify 8-byte argument
	// records; 103BA350 verifies pass count partitions at +12/+13/+14.
	struct shader_argument_record
	{
		std::uint16_t type, destination;
		std::uint32_t value;
	};
	static_assert(sizeof(shader_argument_record) == 8);
	static_assert(offsetof(shader_argument_record, destination) == 2);
	static_assert(offsetof(shader_argument_record, value) == 4);

	inline bool bloom_pass_contract(const std::string_view name,
		const std::uint8_t per_primitive, const std::uint8_t per_object,
		const std::uint8_t stable, const std::span<const shader_argument_record> arguments,
		const std::span<const std::uint32_t> code_images) noexcept
	{
		if (!bloom_material_name(name)) return false;
		const auto role = name.substr(name.rfind('/') + 1);
		const bool blend = role == "bloom_blend", extract = role == "bloom_extract";
		const auto samplers = blend ? 2u : 1u;
		const auto taps = role == "bloom_compact" ? 5u :
			(role == "bloom_horizontal" || role == "bloom_vertical") ? 7u : 0u;
		const auto literals = taps ? 1 + 2 * taps : (extract || blend) ? 1u : 0u;
		if (per_primitive != 1 || per_object != samplers || stable != literals ||
			arguments.size() != 1 + samplers + literals || code_images.size() != samplers) return false;
		// Exact native quad matrix code constant; not a copied foreign index.
		if (arguments[0].type != 3 || arguments[0].destination != 0 || arguments[0].value != 0x0400006e) return false;
		for (unsigned i = 0; i < samplers; ++i)
		{
			const auto index = (extract || i == 1) ? 12u : 10u;
			const auto& argument = arguments[1 + i];
			if (argument.type != 4 || argument.destination != i || argument.value != index || code_images[i] != index) return false;
		}
		for (unsigned i = 0; i < literals; ++i)
		{
			const auto destination = extract ? 147u : i == 0 ? 31u :
				i <= taps ? 32 + i - 1 : 60 + i - taps - 1;
			const auto& argument = arguments[1 + samplers + i];
			if (argument.type != 7 || argument.destination != destination || !argument.value || argument.value % 4) return false;
		}
		return true;
	}
}
