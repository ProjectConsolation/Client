#pragma once
#include "legends_postfx_constants.hpp"
#include "legends_postfx_resources.hpp"

namespace legends_postfx
{
	// Symbolic source identities, never QoS render-target IDs. The executor must
	// resolve scene/output ownership and reject texture feedback independently.
	enum class bloom_image { scene, target12, target16, target17, target18, output };
	enum class bloom_role { downscale, extract, compact, horizontal, vertical, blend };
	struct bloom_input { bloom_image image; bool srgb; std::uint32_t code_image; };
	struct selected_bloom
	{
		float opacity;
		std::uint32_t groups;
		std::array<float, 3> threshold_rgb;
		float spread, sharpness, brightness;
		std::uint32_t blur_passes;
	};
	struct bloom_draw
	{
		bloom_role role{};
		bloom_image source{}, target{}, clamp_source{};
		std::array<bloom_input, 2> inputs{};
		unsigned input_count{};
		bloom_math::float4 clamp{}, window{};
		std::array<native::pixel_literal, 15> constants{};
		unsigned constant_count{};
		std::span<const native::pixel_literal> literals() const noexcept { return {constants.data(), constant_count}; }
	};
	struct bloom_plan
	{
		std::array<target_layout, 4> targets{};
		std::array<bloom_draw, 8> draws{};
	};
	enum class bloom_plan_status { invalid, disabled, unsupported, ready };
	struct bloom_plan_result
	{
		bloom_plan_status status = bloom_plan_status::invalid;
		std::optional<bloom_plan> plan;
	};

	// B92DF0/E15E90/E14940 base non-alpha, two-pass path, cleared features only.
	// Requires an already selected handler: do not substitute default authored
	// values or infer activation from a material being loaded. This CPU plan has
	// no D3D/DB side effects and does not choose an output surface or raster area.
	inline bloom_plan_result make_bloom_plan(std::uint32_t width, std::uint32_t height,
		bloom_math::dimensions scene, bloom_math::float4 window,
		bool scene_srgb, std::array<bool, 4> target_srgb,
		std::uint32_t view_groups, const selected_bloom& selected) noexcept
	{
		using namespace bloom_math;
		if (!std::isfinite(selected.opacity) || !finite(selected.threshold_rgb) ||
			!std::isfinite(selected.spread) || !std::isfinite(selected.sharpness) || !std::isfinite(selected.brightness) ||
			!finite(window) || window[0] < 0 || window[1] < 0 || window[2] <= 0 || window[3] <= 0 ||
			rounded(double(window[0]) + window[2]) > 1 || rounded(double(window[1]) + window[3]) > 1) return {};
		if (selected.opacity <= 0 || !(view_groups & selected.groups)) return {bloom_plan_status::disabled, {}};
		if (selected.blur_passes != 2) return {bloom_plan_status::unsupported, {}};
		bloom_plan result;
		if (!inverse(scene) || !make_target_layout({1, 1, width, height}, result.targets)) return {};
		const auto size = [&](bloom_image image) -> dimensions
		{
			if (image == bloom_image::scene) return scene;
			const auto& value = result.targets[static_cast<unsigned>(image) - 1];
			return {value.width, value.height};
		};
		constexpr std::array roles{bloom_role::downscale, bloom_role::downscale, bloom_role::downscale,
			bloom_role::extract, bloom_role::compact, bloom_role::horizontal, bloom_role::vertical, bloom_role::blend};
		constexpr std::array sources{bloom_image::scene, bloom_image::target12, bloom_image::target16,
			bloom_image::target18, bloom_image::target17, bloom_image::target18, bloom_image::target17, bloom_image::target18};
		constexpr std::array targets{bloom_image::target12, bloom_image::target16, bloom_image::target18,
			bloom_image::target17, bloom_image::target18, bloom_image::target17, bloom_image::target18, bloom_image::output};
		for (unsigned i = 0; i < result.draws.size(); ++i)
		{
			auto& draw = result.draws[i];
			draw.role = roles[i]; draw.source = sources[i]; draw.target = targets[i]; draw.window = window;
			draw.clamp_source = i == 3 || i == 7 ? result.draws[i - 1].clamp_source : draw.source;
			const auto bounds = window_bounds(size(draw.clamp_source), window);
			if (!bounds || (*bounds)[0] >= (*bounds)[2] || (*bounds)[1] >= (*bounds)[3]) return {};
			draw.clamp = *bounds;
			draw.input_count = i == 7 ? 2 : 1;
			const bool srgb = i >= 4 ? false : draw.source == bloom_image::scene ? scene_srgb :
				target_srgb[static_cast<unsigned>(draw.source) - 1];
			draw.inputs[0] = {draw.source, srgb, i == 3 ? 12u : 10u};
			if (i == 7) draw.inputs[1] = {bloom_image::scene, scene_srgb, 12};
		}
		const auto gain = threshold(selected.threshold_rgb, selected.brightness);
		const auto compact_filter = compact(size(bloom_image::target17), selected.spread, selected.sharpness);
		const auto pair = separable(size(bloom_image::target18), size(bloom_image::target17), selected.spread, selected.sharpness);
		if (!gain || !compact_filter || !pair) return {};
		const auto five = literals(result.draws[4].clamp, *compact_filter);
		const auto horizontal = literals(result.draws[5].clamp, (*pair)[0]);
		const auto vertical = literals(result.draws[6].clamp, (*pair)[1]);
		if (!five || !horizontal || !vertical) return {};
		result.draws[3].constants[0] = {147, *gain}; result.draws[3].constant_count = 1;
		std::copy(five->begin(), five->end(), result.draws[4].constants.begin()); result.draws[4].constant_count = 11;
		std::copy(horizontal->begin(), horizontal->end(), result.draws[5].constants.begin()); result.draws[5].constant_count = 15;
		std::copy(vertical->begin(), vertical->end(), result.draws[6].constants.begin()); result.draws[6].constant_count = 15;
		result.draws[7].constants[0] = {31, result.draws[7].clamp}; result.draws[7].constant_count = 1;
		// sRGB requests above represent the original resolved binding at each
		// draw. In particular blend retains the LINEAR target18 binding after
		// source metadata restoration; never re-resolve it from target_srgb[3].
		return {bloom_plan_status::ready, result};
	}
}
