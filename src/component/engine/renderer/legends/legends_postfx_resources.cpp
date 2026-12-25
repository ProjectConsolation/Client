#include <std_include.hpp>
#include "game/game.hpp"
#include "legends_postfx_resources.hpp"
#include <d3d9.h>

namespace legends_postfx
{
	namespace
	{
		// QoS PC 1.1 103ADC00 brackets CreateTexture with this counter/lock.
		// This is NOT a Reset hook. Use only on the backend thread while the
		// native graphics critical section is initialized and the device is live.
		class image_allocation_scope
		{
			volatile LONG* counter_ = reinterpret_cast<volatile LONG*>(game::game_offset(0x114DAB2C));
			CRITICAL_SECTION* section_ = reinterpret_cast<CRITICAL_SECTION*>(game::game_offset(0x114DB000));
		public:
			image_allocation_scope()
			{
				*counter_ = *counter_ + 1;
				EnterCriticalSection(section_);
			}
			~image_allocation_scope()
			{
				*counter_ = *counter_ - 1;
				LeaveCriticalSection(section_);
			}
			image_allocation_scope(const image_allocation_scope&) = delete;
			image_allocation_scope& operator=(const image_allocation_scope&) = delete;
		};

		constexpr const char* target_names[] = {
			"consolation/legends/postfx/rt12", "consolation/legends/postfx/rt16",
			"consolation/legends/postfx/rt17", "consolation/legends/postfx/rt18"
		};
	}

	render_target_resource::~render_target_resource()
	{
		// The caller must already have detached every native and GPU binding.
		if (surface_) surface_->Release();
		if (texture_) texture_->Release();
		if (device_) device_->Release();
	}

	native::render_target_record render_target_resource::record() const noexcept
	{
		static_assert(sizeof(void*) == 4, "QoS private image records require x86");
		return {reinterpret_cast<std::uint32_t>(&image_), reinterpret_cast<std::uint32_t>(surface_),
			0, image_.width, image_.height};
	}

	resource_acquisition<render_target_resource> resource_pool::acquire(IDirect3DDevice9* device,
		const device_lifecycle& lifecycle, const std::uint32_t display_width, const std::uint32_t display_height)
	{
		// No Image_AllocProg/hash registration: these records own their COM objects
		// privately and must never enter the engine's shared image-release path.
		// Same flags/pool as QoS 103ADC00 for a color render target. Format 21
		// comes from the original Legends targets, NOT the QoS backbuffer format.
		const auto token = lifecycle.token_for(reinterpret_cast<std::uintptr_t>(device));
		if (!token.device)
		{
			const bool unavailable = device && !lifecycle.is_ready();
			last_error_ = unavailable ? E_PENDING : E_INVALIDARG;
			return {{}, unavailable ? acquire_status::unavailable : acquire_status::invalid};
		}
		last_error_ = S_OK;
		auto result = bank_.acquire({token.device, token.epoch,
			display_width, display_height, reinterpret_cast<std::uintptr_t>(token.owner)}, [this, device](const target_layout& layout, const unsigned index)
			-> std::unique_ptr<render_target_resource>
		{
			last_error_ = E_OUTOFMEMORY; // Also covers exceptions caught by the bank.
			auto target = std::unique_ptr<render_target_resource>(new render_target_resource());
			target->device_ = device;
			device->AddRef();
			image_allocation_scope allocation;
			last_error_ = device->CreateTexture(layout.width, layout.height, 1, D3DUSAGE_RENDERTARGET,
				D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &target->texture_, nullptr);
			if (FAILED(last_error_) || !target->texture_)
			{
				if (SUCCEEDED(last_error_)) last_error_ = E_FAIL;
				return {};
			}
			last_error_ = target->texture_->GetSurfaceLevel(0, &target->surface_);
			if (FAILED(last_error_) || !target->surface_)
			{
				if (SUCCEEDED(last_error_)) last_error_ = E_FAIL;
				return {};
			}
			target->image_.map_type = 3;
			target->image_.texture = reinterpret_cast<std::uint32_t>(target->texture_);
			target->image_.width = static_cast<std::uint16_t>(layout.width);
			target->image_.height = static_cast<std::uint16_t>(layout.height);
			target->image_.depth = 1;
			target->image_.category = 6;
			target->image_.name = reinterpret_cast<std::uint32_t>(target_names[index]);
			return target;
		});
		if (result.status == acquire_status::invalid) last_error_ = E_INVALIDARG;
		else if (result.status == acquire_status::busy) last_error_ = E_PENDING;
		else if (result.status == acquire_status::allocation_failed && SUCCEEDED(last_error_))
			last_error_ = E_OUTOFMEMORY;
		return result;
	}
}
