#pragma once
#include <array>
#include <cstdint>
#include <span>

namespace legends_postfx
{
	// Verified Legends AC86C0 -> AC9C30 -> ACA0A0 -> ACA110 color path:
	// filter1, address U/V/W0 => linear min/mag/mip and clamp U/V/W.
	// These are D3D9 sampler-state/value numbers, not QoS compact sampler bits.
	// No anisotropy/LOD override: the source binder does not write those here.
	struct pass_sampler_input
	{
		std::uint32_t image{};
		bool srgb{};
	};

	// Dormant pass-local policy, not a global renderer override. The native
	// bridge calls bind AFTER GI ownership restoration and only while
	// the serialized frame owner is live. It must finish/clear on every exit,
	// including exceptions and pre-release; GPU rollback belongs to frame_owner.
	class pass_sampler_scope
	{
		std::uintptr_t owner_{}, state_{}, material_{};
		std::array<pass_sampler_input, 2> inputs_{};
		std::uint32_t count_{}, seen_{};
		std::int32_t error_{};
	public:
		pass_sampler_scope() = default;
		pass_sampler_scope(const pass_sampler_scope&) = delete;
		pass_sampler_scope& operator=(const pass_sampler_scope&) = delete;
		bool begin(const std::uintptr_t owner, const std::uintptr_t state,
			const std::uintptr_t material, const std::span<const pass_sampler_input> inputs) noexcept
		{
			if (owner_ || !owner || !state || !material || inputs.empty() || inputs.size() > inputs_.size()) return false;
			for (const auto& input : inputs) if (!input.image) return false;
			owner_ = owner; state_ = state; material_ = material;
			count_ = static_cast<std::uint32_t>(inputs.size());
			for (unsigned i = 0; i < count_; ++i) inputs_[i] = inputs[i];
			seen_ = 0; error_ = 0;
			return true;
		}

		// Unrelated native binds are transparent. An expected stage with the
		// wrong image poisons this pass without touching the device. Every HRESULT
		// is checked; partial writes are deliberately NOT marked as a good bind.
		// Set(stage, kind, value) must not throw or reenter rendering.
		template <typename Set>
		void bind(const std::uintptr_t state, const std::uintptr_t material,
			const unsigned stage, const std::uint32_t image, Set&& set)
		{
			if (!owner_ || state != state_ || material != material_ || stage >= count_ || error_ < 0) return;
			if (image != inputs_[stage].image)
			{
				error_ = static_cast<std::int32_t>(0x80070057u);
				return;
			}
			const std::array<std::array<std::uint32_t, 2>, 7> states{{
				{11, inputs_[stage].srgb ? 1u : 0u}, {6, 2}, {5, 2}, {7, 2}, {1, 3}, {2, 3}, {3, 3}}};
			for (const auto& value : states)
			{
				const std::int32_t result = set(stage, value[0], value[1]);
				if (result < 0) { error_ = result; return; }
			}
			seen_ |= 1u << stage;
		}

		bool complete(const std::uintptr_t owner) const noexcept
		{
			return owner_ && owner == owner_ && error_ >= 0 && seen_ == (1u << count_) - 1;
		}
		bool matches(const std::uintptr_t state, const std::uintptr_t material, const unsigned stage) const noexcept
		{
			return owner_ && state == state_ && material == material_ && stage < count_;
		}
		bool accepts_image(const std::uintptr_t state, const std::uintptr_t material,
			const unsigned stage, const std::uint32_t image) const noexcept
		{
			return matches(state, material, stage) && !error_ && inputs_[stage].image == image;
		}
		void fail(const std::uintptr_t owner, const std::int32_t error) noexcept
		{
			if (owner_ && owner == owner_ && error < 0 && error_ >= 0) error_ = error;
		}
		std::int32_t error() const noexcept { return error_; }
		bool clear(const std::uintptr_t owner) noexcept
		{
			if (!owner_ || owner != owner_) return false;
			owner_ = state_ = material_ = 0;
			inputs_ = {}; count_ = seen_ = 0; error_ = 0;
			return true;
		}
	};
}
