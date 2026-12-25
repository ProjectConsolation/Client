#pragma once
#include "legends_postfx_material_policy.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <memory>

namespace legends_postfx::native
{
	struct pixel_literal
	{
		std::uint16_t destination;
		std::array<float, 4> value;
	};

	struct bloom_graph_view
	{
		std::string_view name;
		std::span<const std::byte> material, techset, technique;
		std::span<const shader_argument_record> arguments;
	};

	// Relevant x86 asset extents adapted from OAT QoS_Assets.h, checked by
	// converter readback and QoS 103BA590/103BA350/103810D0. The cloned headers
	// retain resident names/shaders/state bits; only the owned graph links and
	// type7 FLOAT4 pointers change. No asset registration or DB mutation.
	// 103811C5 always uploads literals and invalidates code-constant cache words.
	// Keep this immutable packet alive until CPU state no longer references its
	// material/technique/pass. Never recycle it between draws of an owned frame.
	class bloom_material_packet
	{
		alignas(4) std::array<std::byte, 104> material_{};
		alignas(4) std::array<std::byte, 184> techset_{};
		alignas(4) std::array<std::byte, 28> technique_{};
		std::array<shader_argument_record, 17> arguments_{};
		std::array<std::array<float, 4>, 15> literals_{};
		bool sealed_{};

		static void put(std::span<std::byte> bytes, std::size_t offset, std::uint32_t value) noexcept
		{
			std::memcpy(bytes.data() + offset, &value, sizeof(value));
		}
	public:
		bloom_material_packet() = default;
		bloom_material_packet(const bloom_material_packet&) = delete;
		bloom_material_packet& operator=(const bloom_material_packet&) = delete;
		bloom_material_packet(bloom_material_packet&&) = delete;
		bloom_material_packet& operator=(bloom_material_packet&&) = delete;

		// Encoder keeps the ABI fixed-width even in standalone host tests. Native
		// caller rejects addresses outside x86 instead of truncating them.
		template <typename Encode>
		bool initialize(const bloom_graph_view& graph, std::span<const std::uint32_t> code_images,
			std::span<const pixel_literal> constants, Encode encode)
		{
			if (sealed_ || graph.material.size() != material_.size() || graph.techset.size() != techset_.size() ||
				graph.technique.size() != technique_.size() || graph.arguments.size() > arguments_.size()) return false;
			const auto* pass = graph.technique.data() + 8;
			const auto prim = std::to_integer<std::uint8_t>(pass[12]);
			const auto object = std::to_integer<std::uint8_t>(pass[13]);
			const auto stable = std::to_integer<std::uint8_t>(pass[14]);
			std::uint16_t pass_count{};
			std::memcpy(&pass_count, graph.technique.data() + 6, sizeof(pass_count));
			if (pass_count != 1 || !bloom_pass_contract(graph.name, prim, object, stable, graph.arguments, code_images) ||
				constants.size() != stable || constants.size() > literals_.size()) return false;
			for (unsigned i = 0; i < constants.size(); ++i)
			{
				if (constants[i].destination != graph.arguments[prim + object + i].destination) return false;
				for (const auto value : constants[i].value) if (!std::isfinite(value)) return false;
			}
			const auto material_set = encode(techset_.data());
			const auto remapped = material_set;
			const auto technique = encode(technique_.data());
			const auto arguments = encode(arguments_.data());
			if (!material_set || material_set % 4 || !technique || technique % 4 || !arguments || arguments % 4) return false;
			std::array<std::uint32_t, 15> literal_addresses{};
			for (unsigned i = 0; i < constants.size(); ++i)
			{
				literal_addresses[i] = encode(literals_[i].data());
				if (!literal_addresses[i] || literal_addresses[i] % 4) return false;
			}
			std::memcpy(material_.data(), graph.material.data(), material_.size());
			std::memcpy(techset_.data(), graph.techset.data(), techset_.size());
			std::memcpy(technique_.data(), graph.technique.data(), technique_.size());
			std::copy(graph.arguments.begin(), graph.arguments.end(), arguments_.begin());
			put(material_, 84, material_set);
			put(techset_, 8, remapped);
			// Only the verified fullscreen technique can be reached in this graph.
			std::fill(techset_.begin() + 12, techset_.end(), std::byte{});
			put(techset_, 28, technique);
			put(technique_, 24, arguments);
			for (unsigned i = 0; i < constants.size(); ++i)
			{
				literals_[i] = constants[i].value;
				arguments_[prim + object + i].value = literal_addresses[i];
			}
			sealed_ = true;
			return true;
		}
		const void* material() const noexcept { return sealed_ ? material_.data() : nullptr; }
		std::span<const std::byte> material_bytes() const noexcept { return material_; }
		std::span<const std::byte> techset_bytes() const noexcept { return techset_; }
		std::span<const std::byte> technique_bytes() const noexcept { return technique_; }
		std::span<const shader_argument_record> argument_storage() const noexcept { return arguments_; }
		std::span<const std::array<float, 4>> literal_storage() const noexcept { return literals_; }
	};

	std::unique_ptr<bloom_material_packet> make_bloom_material_packet(const void* material,
		std::span<const std::uint32_t> code_images, std::span<const pixel_literal> constants);
}
