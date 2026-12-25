#pragma once
#include "legends_postfx_native.hpp"
#include <array>

namespace legends_postfx::native
{
	// QoS 10385910/10387820 verify image pointers at state+16, compact
	// sampler bytes at state+0 and maxTextureMaps at 10E271BC. Unlike KisakCOD's
	// samplerTexture cache, QoS stores the image itself, not &image->texture.
	inline constexpr std::size_t state_sampler_images_offset = 16;
	using sampler_images = std::array<std::uint32_t, 16>;
	static_assert(state_sampler_images_offset + sizeof(sampler_images) == state_source_offset);
	using private_images = std::array<std::uint32_t, 4>;
	enum class detach_status { invalid, device_failed, detached };
	struct sampler_detach_result
	{
		detach_status status;
		// On a failed hardware query matched_stages is unknown (zero) and
		// failed_stages identifies that query; no detachment has been attempted.
		std::uint32_t matched_stages, failed_stages;
		std::int32_t first_error;
	};

	inline bool valid_private_images(const private_images& images) noexcept
	{
		for (unsigned i = 0; i < images.size(); ++i)
		{
			if (!images[i]) return false;
			for (unsigned j = 0; j < i; ++j)
				if (images[i] == images[j]) return false;
		}
		return true;
	}

	// Backend-thread transaction. Failed stages retain their cache entry;
	// successful stages commit individually so recovery can retry the remainder.
	// Hardware image identities come from a checked GetTexture snapshot and are
	// zero for ordinary/unbound textures. Never assume the native cache is enough.
	// Disable(stage) returns an HRESULT and must not throw or reenter rendering.
	template <typename Disable>
	sampler_detach_result detach_sampler_transaction(sampler_images& cache, const sampler_images& hardware,
		const std::uint32_t count, const private_images& images, Disable&& disable)
	{
		if (!count || count > cache.size() || !valid_private_images(images))
			return {detach_status::invalid, 0, 0, static_cast<std::int32_t>(0x80070057u)};
		sampler_detach_result result{detach_status::detached, 0, 0, 0};
		for (unsigned stage = 0; stage < count; ++stage)
		{
			bool matches = false;
			for (const auto image : images) matches = matches || cache[stage] == image || hardware[stage] == image;
			if (!matches) continue;
			const auto bit = 1u << stage;
			result.matched_stages |= bit;
			const std::int32_t error = disable(stage);
			if (error < 0)
			{
				if (!result.failed_stages) result.first_error = error;
				result.failed_stages |= bit;
				result.status = detach_status::device_failed;
			}
			else cache[stage] = 0;
		}
		return result;
	}

	template <typename Query, typename Disable>
	sampler_detach_result detach_private_sampler_transaction(sampler_images& cache, const std::uint32_t count,
		const private_images& images, Query&& query, Disable&& disable)
	{
		if (!count || count > cache.size() || !valid_private_images(images))
			return {detach_status::invalid, 0, 0, static_cast<std::int32_t>(0x80070057u)};
		sampler_images hardware{};
		for (unsigned stage = 0; stage < count; ++stage)
		{
			// Query returns an owned private image identity or zero, never a COM
			// pointer. The native adapter releases the temporary GetTexture ref.
			const std::int32_t error = query(stage, hardware[stage]);
			if (error < 0) return {detach_status::device_failed, 0, 1u << stage, error};
		}
		// No texture/cache mutation until every hardware query has succeeded.
		return detach_sampler_transaction(cache, hardware, count, images, disable);
	}

	// Dormant native adapter. Requires live backend context and owned image IDs.
	// ONLY texture sampler detachment: this does not restore compact/sRGB states,
	// release any resources, clear code images, or restore target table/bindings.
	// A successful result is NOT sufficient permission to release the targets.
	sampler_detach_result detach_private_sampler_images(void* state, const private_images& images);
}
