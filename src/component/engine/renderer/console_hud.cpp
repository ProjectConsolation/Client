#include <std_include.hpp>
#include "loader/component_loader.hpp"

#include "component/engine/console/console.hpp"
#include "component/utils/scheduler.hpp"
#include "game/dvars.hpp"
#include "game/game.hpp"
#include "menu_image.hpp"
#include "resource.hpp"

#include <utils/hook.hpp>

// ui_hudStyle "console": the in-game HUD of the Xbox 360 version. Its menu file places everything as on PC;
// the lettering and the place of the scope hint differ. Menus outside the HUD keep the PC look.
namespace console_hud
{
	namespace
	{
		constexpr std::uintptr_t draw_site = 0x102A4961;
		constexpr std::uintptr_t draw_address = 0x10285700;

		// sharedUiInfo.assets: big, small, console, bold, normal, extra big and objective font
		constexpr std::uintptr_t ui_fonts = 0x113D1330;
		constexpr std::size_t ui_font_count = 7;

		// Operands of the two `subsd xmm0, constant` that move the scope hint on PC
		constexpr std::uintptr_t hint_y_operand = 0x102A97E8;
		constexpr std::uintptr_t hint_y_constant = 0x105249C8;
		constexpr std::uintptr_t hint_x_operand = 0x102A9834;
		constexpr std::uintptr_t hint_x_constant = 0x10524570;

		struct console_font
		{
			char name[32]{};
			int pixel_height{};
			std::vector<game::Glyph> glyphs;
		};
		static_assert(sizeof(game::Glyph) == 24);

		struct material_copy
		{
			game::Material material{};
			std::vector<game::MaterialTextureDef> textures;
			menu_image::image picture{};
		};

		std::vector<console_font> fonts;
		std::string pixels;
		unsigned texture_width{};
		unsigned texture_height{};

		game::dvar_s* ui_hud_style{};
		std::uintptr_t native_draw{};
		double hint_x{};
		double hint_y{};
		bool failed{};
		const char* refusal{}; // why the last font kept its PC look
		bool reported{};

		// Queued draw commands point to these, so they are kept for the lifetime of the process.
		std::vector<std::unique_ptr<material_copy>>& materials = *new std::vector<std::unique_ptr<material_copy>>;
		std::vector<std::unique_ptr<game::Font_s>>& copies = *new std::vector<std::unique_ptr<game::Font_s>>;
		std::vector<Microsoft::WRL::ComPtr<IDirect3DTexture9>>& textures
			= *new std::vector<Microsoft::WRL::ComPtr<IDirect3DTexture9>>;

		std::array<game::Font_s*, ui_font_count> replaced{};
		std::array<game::Font_s*, ui_font_count> originals{};

		bool load_resource()
		{
			HMODULE self{};
			if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				reinterpret_cast<const char*>(&load_resource), &self)) return false;
			auto* const info = FindResourceA(self, MAKEINTRESOURCEA(CONSOLE_FONT), MAKEINTRESOURCEA(10)); // RT_RCDATA
			auto* const handle = info ? LoadResource(self, info) : nullptr;
			const auto* data = handle ? static_cast<const std::uint8_t*>(LockResource(handle)) : nullptr;
			if (!data) return false;
			const auto* const end = data + SizeofResource(self, info);

			const auto read = [&](void* target, const std::size_t size)
			{
				if (static_cast<std::size_t>(end - data) < size) return false;
				std::memcpy(target, data, size);
				data += size;
				return true;
			};

			std::uint32_t count{};
			if (!read(&count, sizeof(count)) || count > ui_font_count) return false;
			for (std::uint32_t i = 0; i < count; ++i)
			{
				console_font font{};
				int glyph_count{};
				if (!read(font.name, sizeof(font.name)) || !read(&font.pixel_height, sizeof(int))
					|| !read(&glyph_count, sizeof(int)) || glyph_count < 96 || glyph_count > 1024
					|| font.pixel_height <= 0) return false;
				font.name[sizeof(font.name) - 1] = '\0';
				font.glyphs.resize(glyph_count);
				if (!read(font.glyphs.data(), glyph_count * sizeof(game::Glyph))) return false;
				fonts.push_back(std::move(font));
			}

			if (!read(&texture_width, sizeof(texture_width)) || !read(&texture_height, sizeof(texture_height))
				|| texture_width > 4096 || texture_height > 4096) return false;
			pixels.resize(static_cast<std::size_t>(texture_width) * texture_height); // DXT5: one byte per pixel
			return !pixels.empty() && read(pixels.data(), pixels.size());
		}

		IDirect3DTexture9* get_texture(IDirect3DTexture9* native)
		{
			Microsoft::WRL::ComPtr<IDirect3DDevice9> device;
			if (FAILED(native->GetDevice(device.GetAddressOf()))) return nullptr;
			for (const auto& texture : textures)
			{
				Microsoft::WRL::ComPtr<IDirect3DDevice9> owner;
				if (SUCCEEDED(texture->GetDevice(owner.GetAddressOf())) && owner == device) return texture.Get();
			}

			Microsoft::WRL::ComPtr<IDirect3DTexture9> texture;
			D3DLOCKED_RECT locked{};
			if (FAILED(device->CreateTexture(texture_width, texture_height, 1, 0, D3DFMT_DXT5, D3DPOOL_MANAGED,
				texture.GetAddressOf(), nullptr)) || FAILED(texture->LockRect(0, &locked, nullptr, 0)))
			{
				failed = true;
				console::error("[HUD] could not create the console font texture\n");
				return nullptr;
			}
			const auto row_size = texture_width * 4;
			for (unsigned row = 0; row < texture_height / 4; ++row)
			{
				std::memcpy(static_cast<std::uint8_t*>(locked.pBits) + row * locked.Pitch,
					pixels.data() + row * row_size, row_size);
			}
			texture->UnlockRect(0);
			textures.push_back(texture);
			return texture.Get();
		}

		// The game's own font material, but with the console's glyph sheet
		game::Material* get_material(const game::Material* native, const void* native_sheet, IDirect3DTexture9* texture)
		{
			if (!native || !native->textureTable) return nullptr;
			const auto count = static_cast<std::size_t>(static_cast<std::uint8_t>(native->textureCount));
			for (const auto& copy : materials)
			{
				if (copy->picture.texture != texture || copy->textures.size() != count) continue;
				auto expected = *native;
				expected.textureTable = copy->textures.data();
				if (!std::memcmp(&copy->material, &expected, sizeof(expected))) return &copy->material;
			}

			auto copy = std::make_unique<material_copy>();
			copy->picture = *static_cast<const menu_image::image*>(native_sheet);
			copy->picture.texture = texture;
			copy->picture.width = static_cast<unsigned short>(texture_width);
			copy->picture.height = static_cast<unsigned short>(texture_height);
			copy->textures.assign(native->textureTable, native->textureTable + count);
			auto found = false;
			for (auto& entry : copy->textures)
			{
				if (entry.image != native_sheet) continue;
				entry.image = &copy->picture;
				found = true;
			}
			if (!found) return nullptr;
			copy->material = *native;
			copy->material.textureTable = copy->textures.data();
			materials.push_back(std::move(copy));
			return &materials.back()->material;
		}

		// Null when the font has no console counterpart, for example in a language with other letters
		game::Font_s* get_font(game::Font_s* native)
		{
			if (!native || !native->fontName || !native->glyphs || !native->material
				|| !native->material->textureTable || !native->material->textureCount)
			{
				refusal = "the font is not loaded";
				return nullptr;
			}
			const auto entry = std::ranges::find_if(fonts, [&](const console_font& font)
			{
				return !_stricmp(font.name, native->fontName);
			});
			if (entry == fonts.end())
			{
				refusal = "the console has no such font";
				return nullptr;
			}
			auto same_letters = native->glyphCount == static_cast<int>(entry->glyphs.size());
			for (std::size_t i = 0; same_letters && i < entry->glyphs.size(); ++i)
				same_letters = entry->glyphs[i].letter == native->glyphs[i].letter;
			if (!same_letters)
			{
				refusal = "this language uses other letters";
				return nullptr;
			}

			const auto* const sheet = static_cast<const menu_image::image*>(native->material->textureTable[0].image);
			if (!sheet || sheet->map_type != 3 || !sheet->texture)
			{
				refusal = "the letter sheet is not loaded";
				return nullptr;
			}
			auto* const texture = get_texture(sheet->texture);
			if (!texture)
			{
				refusal = "the console letter sheet could not be created";
				return nullptr;
			}

			game::Font_s font{};
			font.fontName = entry->name;
			font.pixelHeight = entry->pixel_height;
			font.glyphCount = native->glyphCount;
			font.glyphs = entry->glyphs.data();
			font.material = get_material(native->material, sheet, texture);
			font.glowMaterial = native->glowMaterial ? get_material(native->glowMaterial, sheet, texture) : nullptr;
			if (!font.material)
			{
				refusal = "the font material is of an unknown kind";
				return nullptr;
			}
			if (!font.glowMaterial) font.glowMaterial = native->glowMaterial ? font.material : nullptr;

			for (const auto& copy : copies)
				if (!std::memcmp(copy.get(), &font, sizeof(font))) return copy.get();
			copies.push_back(std::make_unique<game::Font_s>(font));
			return copies.back().get();
		}

		bool is_copy(const game::Font_s* font)
		{
			return std::ranges::any_of(copies, [&](const auto& copy) { return copy.get() == font; });
		}

		void __cdecl begin_draw()
		{
			const auto* const style = ui_hud_style ? ui_hud_style->current.string : nullptr;
			const auto enabled = !failed && style && !_stricmp(style, "console");
			hint_x = enabled ? 0.0 : 10.0;
			hint_y = enabled ? 0.0 : 40.0;
			const auto report = enabled && !reported;
			reported = enabled;
			auto count = 0;

			auto** const slots = reinterpret_cast<game::Font_s**>(game::game_offset(ui_fonts));
			for (std::size_t i = 0; i < ui_font_count; ++i)
			{
				// An engine error can leave the HUD without returning here.
				if (is_copy(slots[i]) && slots[i] == replaced[i]) slots[i] = originals[i];
				replaced[i] = nullptr;
				if (!enabled) continue;
				if (auto* const font = get_font(slots[i]))
				{
					originals[i] = slots[i];
					replaced[i] = font;
					slots[i] = font;
					++count;
				}
				else if (report)
				{
					const auto* const name = slots[i] ? slots[i]->fontName : nullptr;
					console::info("[HUD] %s keeps the PC lettering: %s\n", name ? name : "a font", refusal);
				}
			}
			if (report) console::info("[HUD] console style on, %d of %d fonts\n", count, static_cast<int>(ui_font_count));
		}

		void __cdecl end_draw()
		{
			auto** const slots = reinterpret_cast<game::Font_s**>(game::game_offset(ui_fonts));
			for (std::size_t i = 0; i < ui_font_count; ++i)
			{
				if (replaced[i] && slots[i] == replaced[i]) slots[i] = originals[i];
				replaced[i] = nullptr;
			}
		}

		// eax: local client number
		__declspec(naked) void draw_stub()
		{
			__asm
			{
				push eax
				call begin_draw
				pop eax
				call dword ptr [native_draw]
				jmp end_draw
			}
		}

		bool is_operand(const std::uintptr_t operand, const std::uintptr_t constant)
		{
			const auto site = game::game_offset(operand);
			const std::uint8_t subsd[]{0xF2, 0x0F, 0x5C, 0x05};
			return !std::memcmp(reinterpret_cast<const void*>(site - sizeof(subsd)), subsd, sizeof(subsd))
				&& *reinterpret_cast<const std::uint32_t*>(site) == game::game_offset(constant);
		}
	}

	class component final : public component_interface
	{
	public:
		void post_load() override
		{
			if (!game::is_call(draw_site, draw_address) || !is_operand(hint_x_operand, hint_x_constant)
				|| !is_operand(hint_y_operand, hint_y_constant))
			{
				console::warn("[HUD] ui_hudStyle skipped: unexpected engine instructions\n");
				return;
			}
			if (!load_resource())
			{
				console::error("[HUD] ui_hudStyle skipped: the console font is missing from the client\n");
				return;
			}

			hint_x = *reinterpret_cast<const double*>(game::game_offset(hint_x_constant));
			hint_y = *reinterpret_cast<const double*>(game::game_offset(hint_y_constant));
			native_draw = game::game_offset(draw_address);
			utils::hook::set<std::uint32_t>(game::game_offset(hint_x_operand), reinterpret_cast<std::uint32_t>(&hint_x));
			utils::hook::set<std::uint32_t>(game::game_offset(hint_y_operand), reinterpret_cast<std::uint32_t>(&hint_y));
			utils::hook::call(game::game_offset(draw_site), draw_stub);

			scheduler::once([]
			{
				ui_hud_style = dvars::Dvar_RegisterString("ui_hudStyle", "pc",
					"In-game HUD style: pc, or console for the Xbox 360 lettering and layout", game::dvar_flags::saved);
			}, scheduler::pipeline::main);
		}
	};
}

REGISTER_COMPONENT(console_hud::component)
