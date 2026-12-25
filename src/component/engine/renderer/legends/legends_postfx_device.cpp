#include <std_include.hpp>
#include "legends_postfx_device.hpp"
#include "legends_postfx_viewport.hpp"
#include <d3d9.h>
#include <cstring>

namespace legends_postfx
{
	device_snapshot::~device_snapshot()
	{
		if (block_) block_->Release();
		for (auto* color : colors_) if (color) color->Release();
		if (depth_) depth_->Release();
		if (device_) device_->Release();
	}

	std::unique_ptr<device_snapshot> device_snapshot::capture(IDirect3DDevice9* device,
		const device_lifecycle& lifecycle, std::int32_t& error)
	{
		error = E_INVALIDARG;
		if (!device) return {};
		const auto token = lifecycle.token_for(reinterpret_cast<std::uintptr_t>(device));
		if (!token.device)
		{
			error = lifecycle.is_ready() ? E_INVALIDARG : E_PENDING;
			return {};
		}
		try
		{
			error = E_OUTOFMEMORY;
			auto result = std::unique_ptr<device_snapshot>(new device_snapshot());
			device->AddRef();
			result->device_ = device;
			result->token_ = token;
			D3DCAPS9 caps{};
			error = device->GetDeviceCaps(&caps);
			if (FAILED(error)) return {};
			if (!caps.NumSimultaneousRTs || caps.NumSimultaneousRTs > result->colors_.size())
			{
				error = E_INVALIDARG;
				return {};
			}
			result->target_count_ = caps.NumSimultaneousRTs;
			for (unsigned i = 0; i < result->target_count_; ++i)
			{
				error = device->GetRenderTarget(i, &result->colors_[i]);
				if (error == D3DERR_NOTFOUND && i && !result->colors_[i]) continue;
				if (FAILED(error)) return {};
				if (!result->colors_[i]) { error = E_FAIL; return {}; }
			}
			error = device->GetDepthStencilSurface(&result->depth_);
			if (error != D3DERR_NOTFOUND || result->depth_)
				if (FAILED(error)) return {};
			D3DVIEWPORT9 viewport{};
			error = device->GetViewport(&viewport);
			if (FAILED(error)) return {};
			D3DSURFACE_DESC desc{};
			error = result->colors_[0]->GetDesc(&desc);
			if (FAILED(error)) return {};
			if (viewport.X > INT32_MAX || viewport.Y > INT32_MAX || viewport.Width > INT32_MAX || viewport.Height > INT32_MAX ||
				!native::viewport_fits({{static_cast<std::int32_t>(viewport.X), static_cast<std::int32_t>(viewport.Y),
					static_cast<std::int32_t>(viewport.Width), static_cast<std::int32_t>(viewport.Height)},
					0, viewport.MinZ, viewport.MaxZ}, desc.Width, desc.Height))
			{
				error = E_INVALIDARG;
				return {};
			}
			// SDK D3DVIEWPORT9 is six 32-bit words; preserve float bits exactly.
			static_assert(sizeof(D3DVIEWPORT9) == 24 && offsetof(D3DVIEWPORT9, MinZ) == 16 && offsetof(D3DVIEWPORT9, MaxZ) == 20);
			std::memcpy(result->viewport_.data(), &viewport, sizeof(viewport));
			// D3DSBT_ALL includes shaders/constants, samplers/textures, streams,
			// transforms and viewport. Creation already captures those states.
			// RT/depth surfaces are explicitly owned/restored above, not assumed.
			error = device->CreateStateBlock(D3DSBT_ALL, &result->block_);
			if (FAILED(error)) return {};
			if (!result->block_) { error = E_FAIL; return {}; }
			error = S_OK;
			return result;
		}
		catch (...)
		{
			error = E_OUTOFMEMORY;
			return {};
		}
	}

	device_restore_result device_snapshot::restore(IDirect3DDevice9* current, const device_lifecycle& lifecycle)
	{
		if (!block_ || current != device_ || token_.owner != &lifecycle)
			return {device_restore_step::invalid, 0, static_cast<std::int32_t>(E_INVALIDARG)};
		if (!lifecycle.is_ready()) return {device_restore_step::unavailable, 0, static_cast<std::int32_t>(E_PENDING)};
		if (!lifecycle.is_current(token_)) return {device_restore_step::invalid, 0, static_cast<std::int32_t>(E_INVALIDARG)};
		return restore_device_transaction(target_count_, [this](const device_restore_step step, const unsigned target) -> std::int32_t
		{
			switch (step)
			{
			case device_restore_step::clear_color: return device_->SetRenderTarget(target, nullptr);
			case device_restore_step::clear_depth: return device_->SetDepthStencilSurface(nullptr);
			case device_restore_step::color: return device_->SetRenderTarget(target, colors_[target]);
			case device_restore_step::depth: return device_->SetDepthStencilSurface(depth_);
			case device_restore_step::state_block: return block_->Apply();
			case device_restore_step::viewport:
			{
				D3DVIEWPORT9 viewport{};
				std::memcpy(&viewport, viewport_.data(), sizeof(viewport));
				return device_->SetViewport(&viewport);
			}
			default: return E_INVALIDARG;
			}
		});
	}
}
