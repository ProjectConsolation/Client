#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace legends_postfx::native
{
	// Relevant runtime words only, NOT the serialized OAT shader load definition.
	// QoS PC 103819D0 passes PS+4 to 1010F4A0; 1010F4C0 reads VS+4.
	// 1010F570 reads declaration+36+4*vertexType. Quad selection 103BA590
	// selects vertexType 0 when switching to our retained material packet.
	// These handles must already exist: the native binders do not create them.
	inline bool resident_quad_resources(const std::span<const std::byte> declaration,
		const std::span<const std::byte> vertex_shader,
		const std::span<const std::byte> pixel_shader) noexcept
	{
		const auto nonzero_word = [](const std::span<const std::byte> bytes,
			const std::size_t offset) noexcept
		{
			if (bytes.size() < offset + sizeof(std::uint32_t)) return false;
			std::uint32_t value{};
			std::memcpy(&value, bytes.data() + offset, sizeof(value));
			return value != 0;
		};
		return nonzero_word(declaration, 36) && nonzero_word(vertex_shader, 4) &&
			nonzero_word(pixel_shader, 4);
	}
}
