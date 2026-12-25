#include <std_include.hpp>
#include "game/game.hpp"
#include "legends_postfx_frame.hpp"
#include "legends_postfx_context.hpp"
#include "legends_postfx_device.hpp"
#include "legends_postfx_resources.hpp"
#include "legends_postfx_samplers.hpp"
#include "legends_postfx_viewport.hpp"
#include "legends_sampler_policy.hpp"
#include "legends_postfx_inputs.hpp"
#include "legends_postfx_pass_bridge.hpp"
#include "legends_postfx_output.hpp"
#include "legends_postfx_execute.hpp"
#include "legends_postfx_asset_scope.hpp"
#include <d3d9.h>
#include <cassert>
#include <algorithm>
#include <cstring>

namespace legends_postfx
{
	namespace
	{
		unsigned char* source() { return reinterpret_cast<unsigned char*>(game::game_offset(0x11054A10)); }
		unsigned char* state() { return reinterpret_cast<unsigned char*>(game::game_offset(0x11055D10)); }
		native::render_target_record* table() { return reinterpret_cast<native::render_target_record*>(game::game_offset(0x11147390)); }
		std::uint32_t* tess() { return reinterpret_cast<std::uint32_t*>(game::game_offset(0x11054548)); }
		std::uint32_t word(const void* ptr)
		{
			std::uint32_t value;
			std::memcpy(&value, ptr, sizeof(value));
			return value;
		}
		bool lost() { return *reinterpret_cast<const unsigned char*>(game::game_offset(0x10E27138)) != 0; }
		IDirect3DDevice9* current_device() { return reinterpret_cast<IDirect3DDevice9*>(word(state() + native::state_device_offset)); }

		bool feedback_safe(std::uint32_t texture_word, std::uint32_t output_word, std::int32_t& error)
		{
			struct backend
			{
				bool is_2d(std::uintptr_t texture) const noexcept
				{ return reinterpret_cast<IDirect3DBaseTexture9*>(texture)->GetType() == D3DRTYPE_TEXTURE; }
				std::int32_t surface_level_zero(std::uintptr_t texture, std::uintptr_t& surface) const noexcept
				{
					IDirect3DSurface9* result{};
					const auto status = reinterpret_cast<IDirect3DTexture9*>(texture)->GetSurfaceLevel(0, &result);
					surface = reinterpret_cast<std::uintptr_t>(result); return status;
				}
				std::int32_t identity(std::uintptr_t surface, std::uintptr_t& identity) const noexcept
				{
					IUnknown* result{};
					const auto status = reinterpret_cast<IDirect3DSurface9*>(surface)->QueryInterface(__uuidof(IUnknown),
						reinterpret_cast<void**>(&result));
					identity = reinterpret_cast<std::uintptr_t>(result); return status;
				}
				void release(std::uintptr_t value) const noexcept { reinterpret_cast<IUnknown*>(value)->Release(); }
			} operations;
			return native::inspect_feedback(operations, texture_word, output_word, error);
		}

		struct frame_capture
		{
			native::context_snapshot cpu;
			legends_lighting::sampler_tracking_snapshot lighting;
			std::shared_ptr<const target_resource_set<render_target_resource>> lease;
			std::unique_ptr<device_snapshot> gpu;
			device_token token;
			IDirect3DDevice9* device{}; // Retained by gpu/lease, not an extra owner.
			// Native command state can retain the last material/pass pointer even
			// after synchronous dispatch. Destroy only AFTER restore_cpu commits.
			std::vector<std::unique_ptr<native::bloom_material_packet>> draw_packets;
			native::render_target_record entry_target{}, output_target{};
			std::uint32_t entry_id{};
			bool output_bound{};
			std::array<IDirect3DBaseTexture9*, 2> captured_textures{};
			~frame_capture()
			{
				for (auto* texture : captured_textures) if (texture) texture->Release();
			}
		};

		struct native_backend
		{
			using snapshot = frame_capture;
			device_lifecycle lifecycle;
			resource_pool pool;
			std::uint32_t width{}, height{};
			std::int32_t error{};
			std::uintptr_t owner() const noexcept { return reinterpret_cast<std::uintptr_t>(this); }

			bool native_context(IDirect3DDevice9* device) const noexcept
			{
				if (!device || lost() || current_device() != device ||
					word(state() + native::state_source_offset) != reinterpret_cast<std::uintptr_t>(source())) return false;
				const auto id = word(state() + native::state_target_offset);
				if (!native::can_replace_borrowed_targets(id) || tess()[0] || tess()[1]) return false;
				const auto& target = table()[id];
				return target.color_surface && target.width && target.height && target.width <= 65535 && target.height <= 65535 &&
					word(source() + native::source_target_width_offset) == target.width &&
					word(source() + native::source_target_height_offset) == target.height &&
					word(source() + native::source_viewport_behavior_offset) ==
						reinterpret_cast<const std::uint32_t*>(game::game_offset(0x104BA818))[id];
			}
			bool ready() const noexcept
			{
				return lifecycle.is_ready() && !lost() && lifecycle.token_for(reinterpret_cast<std::uintptr_t>(current_device())).device;
			}

			std::unique_ptr<snapshot> capture()
			{
				static_assert(sizeof(void*) == 4, "QoS frame scope requires x86");
				error = E_INVALIDARG;
				auto* device = current_device();
				if (!ready() || !native_context(device)) return {};
				const auto* display = reinterpret_cast<const std::uint32_t*>(game::game_offset(0x10E27190));
				if (width != display[0] || height != display[1]) return {};
				const auto stages = word(reinterpret_cast<const void*>(game::game_offset(0x10E271BC)));
				if (!stages || stages > 16) return {};
				auto acquired = pool.acquire(device, lifecycle, width, height);
				if (!acquired.lease) { error = pool.last_error(); return {}; }
				error = E_OUTOFMEMORY;
				auto saved = std::make_unique<snapshot>();
				saved->lease = std::move(acquired.lease);
				saved->gpu = device_snapshot::capture(device, lifecycle, error);
				if (!saved->gpu) return {};
				saved->device = device;
				saved->token = lifecycle.token_for(reinterpret_cast<std::uintptr_t>(device));
				const auto& target = table()[word(state() + native::state_target_offset)];
				saved->entry_id = word(state() + native::state_target_offset);
				saved->entry_target = target;
				saved->output_target = table()[23];
				if (saved->gpu->color_surface(0) != target.color_surface || saved->gpu->depth_surface() != target.depth_surface)
				{ error = E_PENDING; return {}; }
				std::array<std::uint32_t, 6> viewport{};
				std::memcpy(viewport.data(), state() + native::state_viewport_offset, 16);
				std::memcpy(viewport.data() + 4, state() + native::state_depth_range_offset + 4, 8);
				if (viewport != saved->gpu->viewport_words()) { error = E_PENDING; return {}; }
				// Do not hide an already incoherent native/device texture cache.
				for (unsigned stage = 0; stage < stages; ++stage)
				{
					IDirect3DBaseTexture9* actual{};
					error = device->GetTexture(stage, &actual);
					if (FAILED(error)) { if (actual) actual->Release(); return {}; }
					const auto cached_image = word(state() + native::state_sampler_images_offset + 4 * stage);
					const auto expected = cached_image ? word(reinterpret_cast<const void*>(cached_image + 4)) : 0;
					const bool matches = reinterpret_cast<std::uintptr_t>(actual) == expected;
					if (actual) actual->Release();
					if (!matches) { error = E_PENDING; return {}; }
				}
				saved->lighting = legends_lighting::capture_sampler_tracking();
				if (saved->lighting.device && saved->lighting.device != reinterpret_cast<std::uintptr_t>(device))
				{ error = E_PENDING; return {}; }
				saved->cpu.capture(source(), state(), table() + 11, tess());
				// Code-image entries need not currently be bound to a sampler, so
				// the D3D state block alone is not a lease on their textures.
				for (unsigned i = 0; i < saved->captured_textures.size(); ++i)
				{
					const auto image = native::read_bloom_code_image(saved->cpu.source, i);
					if (!image) continue;
					auto* texture = reinterpret_cast<IDirect3DBaseTexture9*>(word(reinterpret_cast<const void*>(image + 4)));
					if (!texture || texture->GetType() != D3DRTYPE_TEXTURE) { error = E_INVALIDARG; return {}; }
					texture->AddRef(); saved->captured_textures[i] = texture;
				}
				error = S_OK;
				return saved;
			}

			bool prepare(snapshot& saved)
			{
				if (!ready() || !lifecycle.is_current(saved.token) || !native_context(saved.device))
				{ error = E_PENDING; return false; }
				std::array<native::render_target_record, 4> replacement{};
				const auto current = word(state() + native::state_target_offset);
				for (unsigned i = 0; i < 4; ++i)
				{
					replacement[i] = saved.lease->targets[i]->record();
					if (native::preflight(current, 11 + i, replacement[i]) == native::bind_result::invalid)
					{ error = E_INVALIDARG; return false; }
				}
				for (unsigned i = 1; i < saved.gpu->target_count(); ++i)
				{
					error = saved.device->SetRenderTarget(i, nullptr);
					if (FAILED(error)) return false;
				}
				error = saved.device->SetDepthStencilSurface(nullptr);
				if (FAILED(error)) return false;
				// The cached old ID is still a known, unborrowed target. Never
				// replace an active record and then try to repair it by rebinding.
				std::memcpy(table() + 11, replacement.data(), sizeof(replacement));
				return true;
			}
			bool restore_gpu(snapshot& saved)
			{
				native::cancel_pass_samplers(owner());
				if (!ready()) { error = E_PENDING; return false; }
				const auto result = saved.gpu->restore(current_device(), lifecycle);
				error = result.hresult;
				return result.complete();
			}
			void restore_cpu(snapshot& saved) noexcept
			{
				native::cancel_pass_samplers(owner());
				saved.cpu.restore(source(), state(), table() + 11, tess());
				legends_lighting::restore_sampler_tracking(saved.lighting);
			}
			void invalidate() noexcept
			{
				lifecycle.invalidate_before_release();
				native::cancel_pass_samplers(owner());
			}
			void invalidate_tracking() noexcept { legends_lighting::invalidate_sampler_tracking(); }
			bool clear_resources() noexcept { return pool.clear_if_unleased(); }
		};
	}

	struct frame_owner::impl
	{
		// Reverse destruction order: native CPU snapshots and packets disappear
		// before the DB claim which protects their borrowed graph dependencies.
		frame_asset_scope<map_bloom_lease> assets;
		native_backend backend;
		frame_transaction<native_backend> session{backend};
	};
	frame_owner::frame_owner() : impl_(std::make_unique<impl>()) {}
	frame_owner::~frame_owner()
	{
		const bool released = before_native_release();
		assert(released); // Owner destruction during capture/reentry violates its contract.
		(void)released;
	}
	bool frame_owner::publish_ready(IDirect3DDevice9* device)
	{
		return impl_->session.phase() == frame_phase::idle && impl_->backend.native_context(device) &&
			impl_->backend.lifecycle.publish_ready(reinterpret_cast<std::uintptr_t>(device));
	}
	frame_begin_result frame_owner::begin(const std::uint32_t display_width, const std::uint32_t display_height)
	{
		if (impl_->session.phase() != frame_phase::idle) return frame_begin_result::busy;
		const auto* assets = impl_->assets.get();
		if (!assets || assets->world != *reinterpret_cast<const std::uintptr_t*>(game::game_offset(0x10C4A354)))
			return frame_begin_result::unavailable;
		impl_->backend.width = display_width;
		impl_->backend.height = display_height;
		return impl_->session.begin();
	}
	std::uint32_t frame_owner::image(const std::uint32_t legends_target) const noexcept
	{
		if (impl_->session.phase() != frame_phase::ready || !impl_->backend.ready()) return 0;
		const auto* saved = impl_->session.active();
		for (unsigned i = 0; i < 4; ++i)
			if (saved->lease->layout[i].source_index == legends_target) return saved->lease->targets[i]->record().image;
		return 0;
	}
	bool frame_owner::bind(const std::uint32_t legends_target)
	{
		auto& backend = impl_->backend;
		if (impl_->session.phase() != frame_phase::ready || impl_->session.drawing()) return false;
		auto* saved = impl_->session.active();
		if (saved->output_bound) { backend.error = E_INVALIDARG; impl_->session.require_recovery(); return false; }
		if (!backend.ready()) { backend.error = E_PENDING; impl_->session.require_recovery(); return false; }
		unsigned index = 4;
		native::private_images images{};
		for (unsigned i = 0; i < 4; ++i)
		{
			images[i] = saved->lease->targets[i]->record().image;
			if (saved->lease->layout[i].source_index == legends_target) index = i;
		}
		if (index == 4) { backend.error = E_INVALIDARG; impl_->session.require_recovery(); return false; }
		const auto detached = native::detach_private_sampler_images(state(), images);
		if (detached.status != native::detach_status::detached)
		{ backend.error = detached.first_error; impl_->session.require_recovery(); return false; }
		const auto id = saved->lease->layout[index].native_slot;
		if (native::bind_render_target(state(), source(), id) == native::bind_result::invalid)
		{ backend.error = E_INVALIDARG; impl_->session.require_recovery(); return false; }
		const auto expected = saved->lease->targets[index]->record();
		IDirect3DSurface9* actual{};
		backend.error = saved->device->GetRenderTarget(0, &actual);
		const bool color_matches = reinterpret_cast<std::uintptr_t>(actual) == expected.color_surface;
		if (actual) actual->Release();
		if (FAILED(backend.error) || !color_matches)
		{
			if (SUCCEEDED(backend.error)) backend.error = E_FAIL;
			impl_->session.require_recovery(); return false;
		}
		actual = nullptr;
		backend.error = saved->device->GetDepthStencilSurface(&actual);
		const bool depth_matches = !actual && backend.error == D3DERR_NOTFOUND;
		if (actual) actual->Release();
		if (!depth_matches)
		{
			if (SUCCEEDED(backend.error)) backend.error = E_FAIL;
			impl_->session.require_recovery(); return false;
		}
		backend.error = S_OK;
		return true;
	}
	bool frame_owner::matches_bloom_context(const bloom_plan& plan, const bloom_math::dimensions scene) const noexcept
	{
		if (impl_->session.phase() != frame_phase::ready || impl_->session.drawing() || !impl_->backend.ready()) return false;
		const auto* saved = impl_->session.active();
		if (!native::output_aliases_capture(saved->entry_id, saved->entry_target, saved->output_target) ||
			!native::same_target(saved->output_target, table()[23])) return false;
		const auto& viewport = saved->gpu->viewport_words();
		if (viewport[0] || viewport[1] || viewport[2] != saved->output_target.width || viewport[3] != saved->output_target.height) return false;
		const auto image = native::read_bloom_code_image(saved->cpu.source, 1);
		if (!image || !saved->captured_textures[1]) return false;
		const auto* record = reinterpret_cast<const native::image_record*>(image);
		if (record->texture != reinterpret_cast<std::uintptr_t>(saved->captured_textures[1]) ||
			record->width != scene.width || record->height != scene.height) return false;
		for (unsigned i = 0; i < 4; ++i)
		{
			const auto& actual = saved->lease->layout[i];
			const auto& expected = plan.targets[i];
			if (actual.source_index != expected.source_index || actual.native_slot != expected.native_slot ||
				actual.width != expected.width || actual.height != expected.height) return false;
		}
		return true;
	}
	bool frame_owner::bind_output()
	{
		auto& backend = impl_->backend;
		if (impl_->session.phase() != frame_phase::ready || impl_->session.drawing()) return false;
		auto* saved = impl_->session.active();
		auto fail = [&](std::int32_t error) { backend.error = error; impl_->session.require_recovery(); return false; };
		if (!backend.ready()) return fail(E_PENDING);
		if (saved->output_bound || saved->draw_packets.size() != 7 ||
			!native::output_aliases_capture(saved->entry_id, saved->entry_target, saved->output_target) ||
			!native::same_target(saved->output_target, table()[23])) return fail(E_INVALIDARG);
		if (tess()[0] || tess()[1]) return fail(E_PENDING);
		native::private_images images{};
		for (unsigned i = 0; i < 4; ++i) images[i] = saved->lease->targets[i]->record().image;
		const auto detached = native::detach_private_sampler_images(state(), images);
		if (detached.status != native::detach_status::detached) return fail(detached.first_error);
		if (native::bind_render_target(state(), source(), 23) == native::bind_result::invalid) return fail(E_INVALIDARG);
		IDirect3DSurface9* actual{};
		backend.error = saved->device->GetRenderTarget(0, &actual);
		const bool color_matches = reinterpret_cast<std::uintptr_t>(actual) == saved->output_target.color_surface;
		if (actual) actual->Release();
		if (FAILED(backend.error) || !color_matches) return fail(FAILED(backend.error) ? backend.error : E_FAIL);
		actual = nullptr;
		backend.error = saved->device->GetDepthStencilSurface(&actual);
		const bool depth_matches = saved->output_target.depth_surface ? SUCCEEDED(backend.error) &&
			reinterpret_cast<std::uintptr_t>(actual) == saved->output_target.depth_surface :
			backend.error == D3DERR_NOTFOUND && !actual;
		if (actual) actual->Release();
		if (!depth_matches) return fail(FAILED(backend.error) ? backend.error : E_FAIL);
		D3DVIEWPORT9 viewport{};
		backend.error = saved->device->GetViewport(&viewport);
		if (FAILED(backend.error)) return fail(backend.error);
		if (viewport.X || viewport.Y || viewport.Width != saved->output_target.width || viewport.Height != saved->output_target.height ||
			word(source() + native::source_viewport_behavior_offset) != 1) return fail(E_INVALIDARG);
		saved->output_bound = true;
		backend.error = S_OK;
		return true;
	}
	bool frame_owner::draw(const void* material, const native::quad_window& uv, const std::span<const frame_input> inputs,
		const std::span<const native::pixel_literal> constants)
	{
		auto& backend = impl_->backend;
		if (impl_->session.phase() != frame_phase::ready) return false;
		if (impl_->session.drawing()) return false;
		if (!impl_->backend.ready())
		{ impl_->backend.error = E_PENDING; impl_->session.require_recovery(); return false; }
		const auto* assets = impl_->assets.get();
		if (!assets || std::find(assets->materials.roles.begin(), assets->materials.roles.end(), material) == assets->materials.roles.end())
		{ impl_->backend.error = E_INVALIDARG; impl_->session.require_recovery(); return false; }
		if (!impl_->session.begin_draw()) return false;
		struct draw_cleanup
		{
			frame_transaction<native_backend>& session;
			~draw_cleanup() { session.end_draw(); }
		} drawing{impl_->session};
		auto* saved = impl_->session.active();
		const auto output_id = word(state() + native::state_target_offset);
		if ((!saved->output_bound && !native::borrowed_target(output_id)) ||
			(saved->output_bound && (output_id != 23 || !native::same_target(saved->output_target, table()[23]))))
		{ impl_->backend.error = E_INVALIDARG; impl_->session.require_recovery(); return false; }
		auto fail = [&](const std::int32_t error)
		{
			backend.error = error; impl_->session.require_recovery(); return false;
		};
		if (inputs.empty() || inputs.size() > 2) return fail(E_INVALIDARG);
		std::array<std::uint32_t, 2> requested_slots{};
		for (unsigned i = 0; i < inputs.size(); ++i) requested_slots[i] = inputs[i].code_image;
		if (!native::valid_bloom_material_inputs(material, std::span(requested_slots).first(inputs.size()))) return fail(E_INVALIDARG);
		const auto name = *static_cast<const char* const*>(material);
		if (saved->output_bound != std::string_view(name).ends_with("/bloom_blend")) return fail(E_INVALIDARG);
		if (tess()[0] || tess()[1]) return fail(E_PENDING);
		std::array<pass_sampler_input, 2> resolved{};
		std::array<native::code_image_input, 2> code_inputs{};
		for (unsigned i = 0; i < inputs.size(); ++i)
		{
			std::uint32_t selected{};
			switch (inputs[i].source)
			{
			case frame_image::captured_code10: selected = native::read_bloom_code_image(saved->cpu.source, 0); break;
			case frame_image::captured_code12: selected = native::read_bloom_code_image(saved->cpu.source, 1); break;
			case frame_image::target12: selected = image(12); break;
			case frame_image::target16: selected = image(16); break;
			case frame_image::target17: selected = image(17); break;
			case frame_image::target18: selected = image(18); break;
			default: return fail(E_INVALIDARG);
			}
			if (!selected) return fail(E_INVALIDARG);
			const auto texture = word(reinterpret_cast<const void*>(selected + 4));
			if ((inputs[i].source == frame_image::captured_code10 &&
				texture != reinterpret_cast<std::uintptr_t>(saved->captured_textures[0])) ||
				(inputs[i].source == frame_image::captured_code12 &&
				texture != reinterpret_cast<std::uintptr_t>(saved->captured_textures[1]))) return fail(E_PENDING);
			const auto output = table()[output_id].color_surface;
			// Backbuffer aliases have no GfxImage. Compare actual COM surface
			// identity, also catching aliases through different texture records.
			std::int32_t feedback_error{};
			if (!feedback_safe(texture, output, feedback_error)) return fail(feedback_error);
			resolved[i] = {selected, inputs[i].srgb};
			code_inputs[i] = {inputs[i].code_image, selected};
		}
		const auto selected = std::span(resolved).first(inputs.size());
		if (saved->draw_packets.size() >= 8) return fail(E_INVALIDARG);
		try
		{
			auto packet = native::make_bloom_material_packet(material,
				std::span(requested_slots).first(inputs.size()), constants);
			if (!packet) return fail(E_INVALIDARG);
			material = packet->material();
			// Publish ownership before the first setup/draw that may cache it.
			saved->draw_packets.push_back(std::move(packet));
		}
		catch (const std::bad_alloc&) { return fail(E_OUTOFMEMORY); }
		native::code_image_scope code_images;
		if (!native::begin_pass_samplers(backend.owner(), state(), saved->device, material, selected)) return fail(E_PENDING);
		// Clear on C++ unwind as well as the normal path; code-image RAII restores
		// input records before the frame can release its resource lease.
		struct pass_cleanup
		{
			std::uintptr_t owner;
			~pass_cleanup() { native::cancel_pass_samplers(owner); }
		} cleanup{backend.owner()};
		if (!code_images.install({reinterpret_cast<std::byte*>(source()), saved->cpu.source.size()},
			std::span(code_inputs).first(inputs.size()))) return fail(E_INVALIDARG);
		try
		{
			const auto result = native::draw_full_target_quad(state(), source(), material, uv);
			std::int32_t error{};
			const bool complete = native::end_pass_samplers(backend.owner(), error);
			if (!backend.ready()) return fail(E_PENDING);
			if (result == native::quad_draw_result::invalid) return fail(E_INVALIDARG);
			if (!complete) return fail(error);
			backend.error = S_OK;
			return true; // Checked bindings and CPU submission, NOT proof of pixels.
		}
		catch (...) { return fail(E_FAIL); }
	}
	bool frame_owner::retain_assets(map_bloom_lease&& lease) noexcept
	{ return impl_->assets.hold(std::move(lease), impl_->session.phase()); }
	void frame_owner::release_idle_assets() noexcept
	{ (void)impl_->assets.release_idle(impl_->session.phase()); }
	bool frame_owner::finish()
	{
		if (!impl_->session.finish()) return false;
		return impl_->assets.release_idle(impl_->session.phase());
	}
	bool frame_owner::before_native_release() noexcept
	{
		const auto released = impl_->session.release();
		return impl_->assets.release_after_native_cleanup(released, impl_->session.phase());
	}
	frame_phase frame_owner::phase() const noexcept { return impl_->session.phase(); }
	std::int32_t frame_owner::last_error() const noexcept { return impl_->backend.error; }

	bloom_execute_result execute_bloom(frame_owner& frame, bloom_request request, map_bloom_lease&& assets)
	{
		const auto* snapshot = assets.get();
		if (!snapshot) return {bloom_execute_status::invalid};
		const auto materials = snapshot->materials;
		request.settings = snapshot->settings;
		if (!frame.retain_assets(std::move(assets))) return {bloom_execute_status::unavailable};
		struct backend
		{
			frame_owner& frame;
			frame_phase phase() const noexcept { return frame.phase(); }
			bool preflight(const bloom_plan& plan, const bloom_materials& assets) const
			{
				constexpr std::array<std::string_view, 6> suffixes{"bloom_downscale", "bloom_extract", "bloom_compact",
					"bloom_horizontal", "bloom_vertical", "bloom_blend"};
				std::string_view map_prefix;
				for (const auto& draw : plan.draws)
				{
					const auto role = static_cast<unsigned>(draw.role);
					const auto* material = assets.roles[role];
					std::array<std::uint32_t, 2> inputs{};
					for (unsigned i = 0; i < draw.input_count; ++i) inputs[i] = draw.inputs[i].code_image;
					if (!native::valid_bloom_material_inputs(material, std::span(inputs).first(draw.input_count))) return false;
					const std::string_view name(*static_cast<const char* const*>(material));
					const auto separator = name.rfind('/');
					if (name.substr(separator + 1) != suffixes[role]) return false;
					const auto prefix = name.substr(0, separator);
					if (map_prefix.empty()) map_prefix = prefix;
					else if (map_prefix != prefix) return false;
				}
				return true;
			}
			frame_begin_result begin(std::uint32_t width, std::uint32_t height) { return frame.begin(width, height); }
			bool validate(const bloom_plan& plan, bloom_math::dimensions scene) const noexcept
			{ return frame.matches_bloom_context(plan, scene); }
			bool bind(bloom_image target)
			{
				switch (target)
				{
				case bloom_image::target12: return frame.bind(12);
				case bloom_image::target16: return frame.bind(16);
				case bloom_image::target17: return frame.bind(17);
				case bloom_image::target18: return frame.bind(18);
				case bloom_image::output: return frame.bind_output();
				default: return false;
				}
			}
			bool draw(const bloom_draw& draw, const void* material)
			{
				std::array<frame_input, 2> inputs{};
				for (unsigned i = 0; i < draw.input_count; ++i)
				{
					const auto& input = draw.inputs[i];
					frame_image image{};
					switch (input.image)
					{
					case bloom_image::scene: image = frame_image::captured_code12; break;
					case bloom_image::target12: image = frame_image::target12; break;
					case bloom_image::target16: image = frame_image::target16; break;
					case bloom_image::target17: image = frame_image::target17; break;
					case bloom_image::target18: image = frame_image::target18; break;
					default: return false;
					}
					inputs[i] = {image, input.srgb, input.code_image};
				}
				const auto& window = draw.window;
				const native::quad_window uv{window[0], window[1], window[0] + window[2], window[1] + window[3]};
				return frame.draw(material, uv, std::span(inputs).first(draw.input_count), draw.literals());
			}
			bool finish() { return frame.finish(); }
		} adapter{frame};
		bloom_execute_result result{};
		try { result = execute_bloom_transaction(adapter, request, materials); }
		catch (...)
		{
			// Unknown failures cannot authorize a native reblend. Keep protection
			// if any frame ownership remains; explicit teardown precedes abort.
			result = {bloom_execute_status::recovery_required, 0, true};
		}
		// Disabled/invalid/capture-failed transactions do not call finish().
		// A retained recovery frame deliberately prevents this release.
		frame.release_idle_assets();
		return result;
	}
}
