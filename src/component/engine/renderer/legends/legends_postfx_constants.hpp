#pragma once
#include "legends_postfx_literals.hpp"
#include <optional>

namespace legends_postfx
{
	namespace bloom_math
	{
		using float2 = std::array<float, 2>;
		using float4 = std::array<float, 4>;
		struct dimensions { std::uint32_t width, height; };
		// Explicit FLOAT boundaries mirror legends_bloom.py and recovered source
		// arithmetic. Do not compile with fast-math/reassociation. exp/sqrt remain
		// host CRT operations, not a bit-exact original CRT or GPU guarantee.
		inline float rounded(double value) noexcept { return static_cast<float>(value); }
		template <std::size_t N> bool finite(const std::array<float, N>& value) noexcept
		{
			return std::all_of(value.begin(), value.end(), [](float f) { return std::isfinite(f); });
		}
		inline std::optional<float2> inverse(dimensions size) noexcept
		{
			if (!size.width || !size.height) return {};
			return float2{rounded(1.0 / size.width), rounded(1.0 / size.height)};
		}
		// E1499C c147 uses threshold GREEN, not RGB maximum or luminance.
		inline std::optional<float4> threshold(std::array<float, 3> rgb, float brightness) noexcept
		{
			if (!finite(rgb) || !std::isfinite(brightness)) return {};
			const auto gain = rgb[1] == 1.0f ? brightness : rounded((1.0 / (1.0 - rgb[1])) * brightness);
			const float4 result{rgb[0], rgb[1], rgb[2], gain};
			return finite(result) ? std::optional{result} : std::nullopt;
		}
		// E051B0 c31: one SOURCE texel inset, FLOAT origin+extent first.
		// No clamping, half-texel substitution or silent empty-window repair.
		inline std::optional<float4> window_bounds(dimensions source, float4 window) noexcept
		{
			const auto inv = inverse(source);
			if (!inv || !finite(window) || window[2] <= 0 || window[3] <= 0) return {};
			const float4 result{rounded(double(window[0]) + (*inv)[0]), rounded(double(window[1]) + (*inv)[1]),
				rounded(double(rounded(double(window[0]) + window[2])) - (*inv)[0]),
				rounded(double(rounded(double(window[1]) + window[3])) - (*inv)[1])};
			return finite(result) ? std::optional{result} : std::nullopt;
		}
		template <std::size_t N>
		std::optional<std::array<float, N>> densities(float sharpness, std::array<unsigned, N> distances) noexcept
		{
			if (!std::isfinite(sharpness) || sharpness <= 0) return {};
			const auto denominator = rounded(2.0 * sharpness * sharpness);
			const auto normalizer = rounded(std::sqrt(double(rounded(6.2831854820251465 * sharpness * sharpness))));
			if (!std::isfinite(denominator) || !std::isfinite(normalizer) || denominator <= 0 || normalizer <= 0) return {};
			const auto inv = rounded(1.0 / normalizer);
			std::array<float, N> result{};
			for (unsigned i = 0; i < N; ++i)
				result[i] = rounded(double(rounded(std::exp(-double(distances[i]) / denominator))) * inv);
			return finite(result) ? std::optional{result} : std::nullopt;
		}
		template <std::size_t N> struct kernel
		{
			std::array<float2, N> offsets{}, deltas{};
			std::array<float, N> weights{};
			void difference() noexcept
			{
				float2 previous{};
				for (unsigned i = 0; i < N; ++i)
				{
					for (unsigned axis = 0; axis < 2; ++axis)
						deltas[i][axis] = rounded(double(offsets[i][axis]) - previous[axis]);
					previous = offsets[i];
				}
			}
			bool valid() const noexcept
			{
				if (!finite(weights)) return false;
				for (unsigned i = 0; i < N; ++i) if (!finite(offsets[i]) || !finite(deltas[i])) return false;
				return true;
			}
		};
		// D82230 rotated five-sample filter, not a generic box blur.
		inline std::optional<kernel<5>> compact(dimensions source, float spread, float sharpness) noexcept
		{
			const auto inv = inverse(source);
			const auto density = densities(sharpness, std::array<unsigned, 3>{0, 1, 2});
			if (!inv || !density || !std::isfinite(spread) || spread < 0) return {};
			const auto dx = rounded(double((*inv)[0]) * spread), dy = rounded(double((*inv)[1]) * spread);
			const auto center = (*density)[0], axial = (*density)[1], diagonal = (*density)[2];
			const auto combined = rounded(double(axial) + diagonal);
			const auto total = rounded(double(center) + 4.0 * combined);
			if (!std::isfinite(total) || total <= 0) return {};
			// Source D82582 explicitly handles underflowed neighbouring densities.
			const auto a = combined ? rounded(double(rounded(-double(dx) * diagonal)) / combined) : 0.0f;
			const auto b = combined ? rounded(double(rounded(double(rounded(-double(dy) * diagonal)) +
				rounded(-double(dy) * axial))) / combined) : 0.0f;
			kernel<5> result;
			result.offsets = {float2{0, 0}, float2{a, b}, float2{-b, a}, float2{-a, -b}, float2{b, -a}};
			result.weights.fill(rounded(double(combined) / total));
			result.weights[0] = rounded(double(center) / total);
			result.difference();
			return result.valid() ? std::optional{result} : std::nullopt;
		}
		// D82780: horizontal uses source width, vertical intermediate target height.
		inline std::optional<std::array<kernel<7>, 2>> separable(dimensions source, dimensions target,
			float spread, float sharpness) noexcept
		{
			const auto src = inverse(source), dst = inverse(target);
			const auto density = densities(sharpness, std::array<unsigned, 4>{0, 1, 4, 9});
			if (!src || !dst || !density || !std::isfinite(spread) || spread < 0) return {};
			const std::array<float, 7> values{(*density)[0], (*density)[1], (*density)[2], (*density)[3],
				(*density)[1], (*density)[2], (*density)[3]};
			float total{};
			for (const auto value : values) total = rounded(double(total) + value);
			if (!std::isfinite(total) || total <= 0) return {};
			const auto dx = rounded(double((*src)[0]) * spread), dy = rounded(double((*dst)[1]) * spread);
			constexpr std::array<int, 7> order{0, 1, 2, 3, -1, -2, -3};
			std::array<kernel<7>, 2> result;
			for (unsigned i = 0; i < 7; ++i)
			{
				const auto sign_zero = order[i] < 0 ? -0.0f : 0.0f;
				result[0].offsets[i] = {rounded(double(order[i]) * dx), sign_zero};
				result[1].offsets[i] = {sign_zero, rounded(double(order[i]) * dy)};
				result[0].weights[i] = result[1].weights[i] = rounded(double(values[i]) / total);
			}
			for (auto& value : result) { value.difference(); if (!value.valid()) return {}; }
			return result;
		}

		// Ordinary type7 register packet consumed by frame_owner::draw. No device
		// calls; the caller selects current source dimensions and inherited c31.
		template <std::size_t N>
		std::optional<std::array<native::pixel_literal, 1 + 2 * N>> literals(float4 bounds, const kernel<N>& filter) noexcept
		{
			static_assert(N == 5 || N == 7);
			if (!finite(bounds) || !filter.valid() || bounds[0] >= bounds[2] || bounds[1] >= bounds[3]) return {};
			std::array<native::pixel_literal, 1 + 2 * N> result{};
			result[0] = {31, bounds};
			for (unsigned i = 0; i < N; ++i)
			{
				result[1 + i] = {static_cast<std::uint16_t>(32 + i), {filter.deltas[i][0], filter.deltas[i][1], 0, 0}};
				const auto weight = filter.weights[i];
				result[1 + N + i] = {static_cast<std::uint16_t>(60 + i), {weight, weight, weight, weight}};
			}
			return result;
		}
	}
}
