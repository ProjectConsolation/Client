#include <std_include.hpp>
#include "game/game.hpp"
#include "legends_postfx_samplers.hpp"
#include <d3d9.h>
#include <cstring>

namespace legends_postfx::native
{
	sampler_detach_result detach_private_sampler_images(void* state, const private_images& images)
	{
		static_assert(sizeof(void*) == 4, "QoS sampler cleanup requires x86");
		constexpr auto invalid = sampler_detach_result{detach_status::invalid, 0, 0,
			static_cast<std::int32_t>(0x80070057u)};
		if (!state) return invalid;
		auto* bytes = static_cast<unsigned char*>(state);
		auto* device = *reinterpret_cast<IDirect3DDevice9**>(bytes + state_device_offset);
		if (!device) return invalid;
		const auto count = *reinterpret_cast<const std::uint32_t*>(game::game_offset(0x10E271BC));
		if (!count || count > 16 || !valid_private_images(images)) return invalid;
		std::array<std::uint32_t, 4> textures{};
		for (unsigned i = 0; i < images.size(); ++i)
		{
			// Records must still be alive and owned by the caller's target lease.
			textures[i] = reinterpret_cast<const image_record*>(images[i])->texture;
			if (!textures[i]) return invalid;
		}
		sampler_images cache{};
		std::memcpy(cache.data(), bytes + state_sampler_images_offset, sizeof(cache));
		// Native 10387820 uses SetTexture(stage, nullptr), but clears cache before
		// the call and discards the HRESULT. Optional postfx cleanup must retain
		// failed entries so the owner knows which private references remain.
		const auto result = detach_private_sampler_transaction(cache, count, images,
			[device, &textures, &images](const unsigned stage, std::uint32_t& identity)
			{
				IDirect3DBaseTexture9* actual{};
				const auto error = device->GetTexture(stage, &actual);
				if (SUCCEEDED(error))
					for (unsigned i = 0; i < textures.size(); ++i)
						if (reinterpret_cast<std::uint32_t>(actual) == textures[i]) identity = images[i];
				if (actual) actual->Release(); // Temporary GetTexture COM reference.
				return error;
			},
			[device](const unsigned stage) { return device->SetTexture(stage, nullptr); });
		if (result.status != detach_status::invalid)
			std::memcpy(bytes + state_sampler_images_offset, cache.data(), sizeof(cache));
		return result;
	}
}
