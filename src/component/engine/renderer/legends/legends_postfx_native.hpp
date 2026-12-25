#pragma once
#include <cstddef>
#include <cstdint>

namespace legends_postfx::native
{
	// Relevant fields only, cross-checked with OpenAssetTools QOS_Assets.h and
	// QoS 103ADC00 (map/texture/dimensions), 1038E5A0 (category/name),
	// 10385910 (texture bind). Unknown/unused bytes are not imported wholesale.
	struct image_record
	{
		std::uint32_t map_type;
		std::uint32_t texture;
		std::uint8_t reserved_8_23[16];
		std::uint16_t width, height, depth;
		std::uint8_t category, delay_load_pixels;
		std::uint32_t name;
	};
	static_assert(sizeof(image_record) == 36);
	static_assert(offsetof(image_record, texture) == 4);
	static_assert(offsetof(image_record, width) == 24);
	static_assert(offsetof(image_record, height) == 26);
	static_assert(offsetof(image_record, depth) == 28);
	static_assert(offsetof(image_record, category) == 30);
	static_assert(offsetof(image_record, name) == 32);

	// Local x86 ABI view, adapted from KisakCOD GfxRenderTarget (r_rendercmds.h).
	// QoS PC 1.1 10363600/10112050 independently verify the 20-byte stride,
	// image/color/depth at +0/+4/+8 and dimensions at +12/+16. Pointer words
	// stay fixed-width so layout checks do not depend on the test host's ABI.
	struct render_target_record
	{
		std::uint32_t image;
		std::uint32_t color_surface;
		std::uint32_t depth_surface;
		std::uint32_t width;
		std::uint32_t height;
	};
	static_assert(sizeof(render_target_record) == 20);
	static_assert(offsetof(render_target_record, color_surface) == 4);
	static_assert(offsetof(render_target_record, depth_surface) == 8);
	static_assert(offsetof(render_target_record, width) == 12);
	static_assert(offsetof(render_target_record, height) == 16);

	inline constexpr std::size_t state_source_offset = 80;
	inline constexpr std::size_t state_device_offset = 84;
	inline constexpr std::size_t state_target_offset = 2772;
	inline constexpr std::size_t source_viewport_behavior_offset = 4828;
	inline constexpr std::size_t source_target_width_offset = 4832;
	inline constexpr std::size_t source_target_height_offset = 4836;

	// Only observed native post-processing slots, not a guessed COUNT enum.
	// Slot numbers here are QoS identities, NEVER Legends 12/16/17/18.
	constexpr bool supported_target(const std::uint32_t id) noexcept
	{
		// 1037CA9C selects 23 for postfx output; 10373E90 returns to 1.
		// Both may be surface-only aliases, not sampleable GfxImage records.
		return id == 0 || id == 1 || id == 4 || id == 23 || (id >= 11 && id <= 14);
	}
	constexpr bool surface_only_target(const std::uint32_t id) noexcept { return id == 1 || id == 23; }

	constexpr bool borrowed_target(const std::uint32_t id) noexcept
	{
		return id >= 11 && id <= 14;
	}

	constexpr bool can_replace_borrowed_targets(const std::uint32_t current) noexcept
	{
		// Bind out of slots 11..14 BEFORE changing any of their records, and
		// again before restoring them. The HW setter reads the old slot too.
		return supported_target(current) && !borrowed_target(current);
	}

	enum class bind_result { invalid, same_id, issued };

	constexpr bind_result preflight(const std::uint32_t current, const std::uint32_t next,
		const render_target_record& target) noexcept
	{
		if (!supported_target(current) || !supported_target(next) || (!target.image && !surface_only_target(next)) || !target.color_surface ||
			!target.width || !target.height || target.width > 65535 || target.height > 65535)
			return bind_result::invalid;
		// Native 10388F40 skips EVERY side effect for a matching cached ID,
		// even if the table entry's image/surfaces were replaced underneath it.
		// Never force the cached ID to -1: 10112050 indexes the old target too.
		return current == next ? bind_result::same_id : bind_result::issued;
	}

	// Dormant renderer adapter: no hooks, allocation, table replacement or
	// automatic activation. Caller runs on the backend render thread and owns
	// stable native context/target lifetime; this is not a public raw-pointer API.
	// 'issued' means the native CPU path ran, not proof of GPU acceptance.
	bind_result bind_render_target(void* state, void* source, std::uint32_t target_id);
}
