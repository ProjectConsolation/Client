#pragma once
#include "legends_postfx_pass_sampler.hpp"
#include <cstddef>
#include <cstring>

namespace legends_postfx::native
{
	// QoS 103817B0 argument type4: 12-byte code-image entry at source+3456.
	// Only the sampler byte and image DWORD are known here. Preserve padding and
	// the debug-name pointer, as well as every unrelated code-image entry.
	inline constexpr std::array<std::size_t, 2> bloom_code_image_offsets{3456 + 12 * 10, 3456 + 12 * 12};
	inline std::uint32_t read_bloom_code_image(const std::span<const std::byte> source, const unsigned slot) noexcept
	{
		if (slot >= bloom_code_image_offsets.size() || source.size() < bloom_code_image_offsets[slot] + 12) return 0;
		std::uint32_t image{};
		std::memcpy(&image, source.data() + bloom_code_image_offsets[slot] + 4, sizeof(image));
		return image;
	}
	struct code_image_input { std::uint32_t index, image; };

	// One serialized native draw only. Destruction restores CPU inputs, not GPU
	// state; the surrounding frame snapshot owns device restoration/resources.
	class code_image_scope
	{
		std::span<std::byte> source_;
		std::array<std::array<std::byte, 12>, 2> previous_{};
		std::array<unsigned, 2> slots_{};
		unsigned count_{};
	public:
		code_image_scope() = default;
		code_image_scope(const code_image_scope&) = delete;
		code_image_scope& operator=(const code_image_scope&) = delete;
		~code_image_scope() { restore(); }
		bool install(const std::span<std::byte> source, const std::span<const code_image_input> inputs) noexcept
		{
			if (count_ || inputs.empty() || inputs.size() > previous_.size()) return false;
			std::array<unsigned, 2> slots{};
			for (unsigned i = 0; i < inputs.size(); ++i)
			{
				if (!inputs[i].image || (inputs[i].index != 10 && inputs[i].index != 12)) return false;
				slots[i] = inputs[i].index == 10 ? 0 : 1;
				if (source.size() < bloom_code_image_offsets[slots[i]] + 12 || (i && slots[0] == slots[i])) return false;
			}
			source_ = source;
			slots_ = slots;
			count_ = static_cast<unsigned>(inputs.size());
			for (unsigned i = 0; i < count_; ++i)
			{
				auto* entry = source_.data() + bloom_code_image_offsets[slots_[i]];
				std::memcpy(previous_[i].data(), entry, 12);
				// Native valid linear/clamp compact state; exact Legends settings
				// are applied AFTER native/GI binding by the scoped sampler bridge.
				entry[0] = std::byte{0x62};
				std::memcpy(entry + 4, &inputs[i].image, sizeof(inputs[i].image));
			}
			return true;
		}
		void restore() noexcept
		{
			for (unsigned i = 0; i < count_; ++i)
				std::memcpy(source_.data() + bloom_code_image_offsets[slots_[i]], previous_[i].data(), 12);
			source_ = {}; count_ = 0;
		}
	};
}
