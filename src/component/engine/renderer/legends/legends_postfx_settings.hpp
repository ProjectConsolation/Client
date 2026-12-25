#pragma once
#include "legends_postfx_plan.hpp"
#include <rapidjson/document.h>
#include <string>
#include <limits>

namespace legends_postfx
{
	struct bundled_bloom_settings
	{
		std::string map, source_scheme, source_sha256;
		selected_bloom settings;
		// v1 packages are experiments, not an authorization to install hooks or
		// replace stock postfx. Runtime map/lifecycle gates remain independent.
		bool automatic_activation{};
	};

	namespace settings_detail
	{
		inline std::string_view string(const rapidjson::Value& value) noexcept
		{
			return value.IsString() ? std::string_view(value.GetString(), value.GetStringLength()) : std::string_view{};
		}
		template <std::size_t N>
		bool keys(const rapidjson::Value& value, const std::array<std::string_view, N>& expected) noexcept
		{
			if (!value.IsObject() || value.MemberCount() != N) return false;
			std::array<bool, N> seen{};
			// Windows restores its GetObjectA/W macro after RapidJSON's header.
			// Use member iterators so this call site cannot be macro-renamed.
			for (auto it = value.MemberBegin(); it != value.MemberEnd(); ++it)
			{
				const auto& member = *it;
				const auto name = string(member.name);
				const auto found = std::find(expected.begin(), expected.end(), name);
				if (found == expected.end()) return false;
				const auto index = static_cast<std::size_t>(found - expected.begin());
				if (seen[index]) return false;
				seen[index] = true;
			}
			return true;
		}
		inline bool hex(std::string_view value, std::size_t length) noexcept
		{
			return value.size() == length && std::all_of(value.begin(), value.end(), [](char c)
				{ return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }) && value.find_first_not_of('0') != value.npos;
		}
		inline bool map_name(std::string_view map) noexcept
		{
			return map.starts_with("mp_") && map.size() > 3 && map.size() <= 48 &&
				std::all_of(map.begin(), map.end(), [](char c)
				{ return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
		}
		inline std::optional<float> number(const rapidjson::Value& value) noexcept
		{
			if (!value.IsNumber()) return {};
			const auto number = value.GetDouble();
			if (!std::isfinite(number) || number > std::numeric_limits<float>::max() || number < -std::numeric_limits<float>::max()) return {};
			const auto result = static_cast<float>(number);
			return std::isfinite(result) ? std::optional{result} : std::nullopt;
		}
	}

	// Bounded, length-aware RawFile text parser only. No DB lookup, engine
	// pointers, process addresses, code-image IDs or display dimensions are
	// accepted from JSON. Returned settings own their provenance strings.
	inline std::optional<bundled_bloom_settings> parse_bundled_bloom(std::string_view expected_map, std::string_view payload)
	{
		using namespace settings_detail;
		if (!map_name(expected_map) || payload.empty() || payload.size() > 1024 * 1024 || payload.find('\0') != payload.npos) return {};
		rapidjson::Document doc;
		doc.Parse<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseFullPrecisionFlag>(payload.data(), payload.size());
		if (doc.HasParseError() || !keys(doc, std::array<std::string_view, 6>{"schema", "map", "source_scheme",
			"source_scheme_sha256", "source_setup", "automatic_activation"}) ||
			string(doc["schema"]) != "consolation-legends-bloom-settings-v1" || string(doc["map"]) != expected_map ||
			!hex(string(doc["source_scheme"]), 8) || !hex(string(doc["source_scheme_sha256"]), 64) ||
			!doc["automatic_activation"].IsBool() || doc["automatic_activation"].GetBool()) return {};
		const auto& setup = doc["source_setup"];
		if (!keys(setup, std::array<std::string_view, 8>{"blur_passes", "brightness", "opacity", "postprocess_groups",
			"scope", "sharpness", "spread", "threshold_colour"}) ||
			!setup["blur_passes"].IsUint() || setup["blur_passes"].GetUint() != 2 ||
			!setup["postprocess_groups"].IsUint() || !setup["postprocess_groups"].GetUint()) return {};
		const auto scope = string(setup["scope"]);
		if (scope.empty() || scope.size() > 512 || scope.find('\0') != scope.npos) return {};
		const auto brightness = number(setup["brightness"]), opacity = number(setup["opacity"]),
			sharpness = number(setup["sharpness"]), spread = number(setup["spread"]);
		if (!brightness || !opacity || !sharpness || !spread || *brightness < 0 || *opacity < 0 || *opacity > 1 ||
			*sharpness <= 0 || *spread <= 0) return {};
		const auto& rgb = setup["threshold_colour"];
		if (!rgb.IsArray() || rgb.Size() != 3) return {};
		std::array<float, 3> threshold{};
		for (unsigned i = 0; i < 3; ++i)
		{
			const auto value = number(rgb[i]);
			if (!value || *value < 0) return {};
			threshold[i] = *value;
		}
		return bundled_bloom_settings{std::string(expected_map), std::string(string(doc["source_scheme"])),
			std::string(string(doc["source_scheme_sha256"])),
			{*opacity, setup["postprocess_groups"].GetUint(), threshold, *spread, *sharpness, *brightness, 2}, false};
	}

	enum class bloom_settings_status { unsupported_map, missing, invalid, ready };
	struct bloom_settings_result
	{
		bloom_settings_status status;
		std::optional<bundled_bloom_settings> value;
	};
	// Copy while the native enumerator holds the DB read lock. Storage and the
	// expected name are prepared outside the callback; no parsing/allocation or
	// nested DB lookup is permitted inside observe(). Buffer validity/lifetime is
	// supplied by native RawFile ownership, not established by a span conversion.
	struct bloom_rawfile_copy
	{
		std::string_view expected;
		std::span<char> storage;
		std::size_t length{};
		bool seen{}, invalid{};
		void observe(std::string_view name, std::size_t size, const char* buffer) noexcept
		{
			if (name != expected) return;
			if (seen) { invalid = true; return; }
			seen = true;
			if (!buffer || !size || size > 1024 * 1024 || size >= storage.size() || buffer[size] != '\0')
			{ invalid = true; return; }
			std::copy_n(buffer, size + 1, storage.data());
			length = size;
		}
	};
	// Map-load adapter, never a render hot-path lookup. Enumerates canonical
	// rawfiles and copies under the native read lock, then parses owned text.
	// Caller still needs a generation guard across this and material enumeration.
	bloom_settings_result load_bundled_bloom(std::string_view current_map);
}
