#include <std_include.hpp>
#include "game/game.hpp"
#include "legends_postfx_quad.hpp"
#include "legends_postfx_material_policy.hpp"
#include "legends_postfx_literals.hpp"
#include "legends_postfx_residency.hpp"
#include <cstring>
#include <initializer_list>

namespace legends_postfx::native
{
	namespace
	{
		bool resident_pass_resources(const unsigned char* pass) noexcept
		{
			const auto* declaration = *reinterpret_cast<const std::byte* const*>(pass);
			const auto* vertex_shader = *reinterpret_cast<const std::byte* const*>(pass + 4);
			const auto* pixel_shader = *reinterpret_cast<const std::byte* const*>(pass + 8);
			// Asset memory must be protected by the caller's native DB read claim;
			// the serialized backend/device lifetime is a separate requirement.
			return declaration && vertex_shader && pixel_shader &&
				resident_quad_resources({declaration, 40}, {vertex_shader, 8}, {pixel_shader, 8});
		}
	}

	std::unique_ptr<bloom_material_packet> make_bloom_material_packet(const void* material,
		const std::span<const std::uint32_t> code_images, const std::span<const pixel_literal> constants)
	{
		static_assert(sizeof(void*) == 4, "QoS material packet requires x86");
		if (!valid_bloom_material_inputs(material, code_images)) return {};
		const auto* bytes = static_cast<const std::byte*>(material);
		const auto* name = *reinterpret_cast<const char* const*>(bytes);
		const auto* set = *reinterpret_cast<const std::byte* const*>(bytes + 84);
		const auto* remapped = *reinterpret_cast<const std::byte* const*>(set + 8);
		const auto* technique = *reinterpret_cast<const std::byte* const*>(remapped + 28);
		const auto* pass = reinterpret_cast<const unsigned char*>(technique + 8);
		const auto count = unsigned(pass[12]) + pass[13] + pass[14];
		const auto* args = *reinterpret_cast<const shader_argument_record* const*>(pass + 16);
		auto packet = std::make_unique<bloom_material_packet>();
		const bloom_graph_view graph{name, {bytes, 104}, {remapped, 184}, {technique, 28}, {args, count}};
		const auto encode = [](const void* pointer) -> std::uint32_t
		{
			const auto value = reinterpret_cast<std::uintptr_t>(pointer);
			return value <= UINT32_MAX ? static_cast<std::uint32_t>(value) : 0;
		};
		return packet->initialize(graph, code_images, constants, encode) ? std::move(packet) : nullptr;
	}

	bool valid_bloom_material_inputs(const void* material, const std::span<const std::uint32_t> code_images)
	{
		if (!material) return false;
		const auto* bytes = static_cast<const unsigned char*>(material);
		const auto* name = *reinterpret_cast<const char* const*>(bytes);
		const auto* set = *reinterpret_cast<const unsigned char* const*>(bytes + 84);
		if (!name || !bloom_material_name(name) || !set) return false;
		const auto* remapped = *reinterpret_cast<const unsigned char* const*>(set + 8);
		if (!remapped) return false;
		const auto* set_name = *reinterpret_cast<const char* const*>(remapped);
		const auto* technique = *reinterpret_cast<const unsigned char* const*>(remapped + 28);
		if (!set_name || std::strcmp(set_name, name) || !technique ||
			*reinterpret_cast<const std::uint16_t*>(technique + 6) != 1) return false;
		const auto* pass = technique + 8;
		if (!resident_pass_resources(pass)) return false;
		const auto count = unsigned(pass[12]) + pass[13] + pass[14];
		if (count > 17) return false;
		const auto* arguments = *reinterpret_cast<const shader_argument_record* const*>(pass + 16);
		return arguments && bloom_pass_contract(name, pass[12], pass[13], pass[14], {arguments, count}, code_images);
	}

	quad_draw_result draw_full_target_quad(void* state, void* source, const void* material, const quad_window& uv)
	{
		static_assert(sizeof(void*) == 4, "QoS fullscreen quad adapter requires x86");
		// Native helper addresses the global source/state/tess buffers directly.
		// Passing some other valid command context would silently draw elsewhere.
		if (state != reinterpret_cast<void*>(game::game_offset(0x11055D10)) ||
			source != reinterpret_cast<void*>(game::game_offset(0x11054A10)) || !material || !valid_quad_window(uv))
			return quad_draw_result::invalid;
		const auto* state_bytes = static_cast<const unsigned char*>(state);
		const auto* source_bytes = static_cast<const unsigned char*>(source);
		if (*reinterpret_cast<void* const*>(state_bytes + state_source_offset) != source ||
			!*reinterpret_cast<void* const*>(state_bytes + state_device_offset) ||
			*reinterpret_cast<const std::uint32_t*>(game::game_offset(0x11054548)) ||
			*reinterpret_cast<const std::uint32_t*>(game::game_offset(0x1105454C))) return quad_draw_result::invalid;
		// 103BA590 resets vertexType to generic (0) only on a material/technique
		// switch. A same-material cache hit must already have that type; do not
		// assume selection will repair an unrelated declaration left in state.
		if (*reinterpret_cast<const void* const*>(state_bytes + 136) == material &&
			*reinterpret_cast<const std::uint32_t*>(state_bytes + 140) == 4 &&
			*reinterpret_cast<const std::uint32_t*>(state_bytes + 92) != 0) return quad_draw_result::invalid;
		const auto id = *reinterpret_cast<const std::uint32_t*>(state_bytes + state_target_offset);
		if (!supported_target(id)) return quad_draw_result::invalid;
		render_target_record target{};
		std::memcpy(&target, reinterpret_cast<const void*>(game::game_offset(0x11147390) +
			id * sizeof(render_target_record)), sizeof(target));
		if (!target.color_surface || !target.width || !target.height || target.width > 65535 || target.height > 65535 ||
			*reinterpret_cast<const std::uint32_t*>(source_bytes + source_viewport_behavior_offset) != 1 ||
			*reinterpret_cast<const std::uint32_t*>(source_bytes + source_target_width_offset) != target.width ||
			*reinterpret_cast<const std::uint32_t*>(source_bytes + source_target_height_offset) != target.height)
			return quad_draw_result::invalid;

		// Relevant native offsets only, not a wholesale material declaration.
		// OAT QOS_Assets.h supplies the comparison layout; QoS 103BA590 confirms
		// material+84 -> set+8 -> remapped set+28 (technique slot 4), and 103BA350
		// confirms technique+6 pass count. Bundle readback verifies these assets.
		const auto* bytes = static_cast<const unsigned char*>(material);
		const auto* name = *reinterpret_cast<const char* const*>(bytes);
		const auto* set = *reinterpret_cast<const unsigned char* const*>(bytes + 84);
		if (!name || !bloom_material_name(name) || !set || bytes[28] != 0 ||
			bytes[67] != 0 || bytes[68] != 0 || bytes[69] != 1 ||
			!*reinterpret_cast<const std::uint32_t*>(bytes + 96)) return quad_draw_result::invalid;
		const auto* remapped = *reinterpret_cast<const unsigned char* const*>(set + 8);
		if (!remapped) return quad_draw_result::invalid;
		const auto* set_name = *reinterpret_cast<const char* const*>(remapped);
		const auto* technique = *reinterpret_cast<const unsigned char* const*>(remapped + 28);
		if (!set_name || std::strcmp(set_name, name) || !technique ||
			*reinterpret_cast<const std::uint16_t*>(technique + 6) != 1) return quad_draw_result::invalid;
		// A nonnull asset header is insufficient after resource release/reset.
		// Check the actual generic declaration and both native shader handles.
		if (!resident_pass_resources(technique + 8)) return quad_draw_result::invalid;
		using native_draw = void(__cdecl*)(const void*, float, float, float, float, std::uint32_t);
		const auto draw = reinterpret_cast<native_draw>(game::game_offset(0x103B8530));
		// Original cdecl wrapper loads the material into ESI for 103B7800,
		// flushes before/after, and obtains target dimensions from the source.
		draw(material, uv.s0, uv.t0, uv.s1, uv.t1, 0xffffffffu);
		return quad_draw_result::submitted;
	}
}
