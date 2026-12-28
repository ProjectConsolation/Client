#pragma once

#include "structs.hpp"

namespace game
{
	extern HMODULE mp_dll;

	uintptr_t game_offset(uintptr_t ida_address);

	// Whether the instruction at ida_site is `call ida_target`. The distance between the two depends on the
	// language of the game, so do not compare the bytes of a call.
	bool is_call(uintptr_t ida_site, uintptr_t ida_target);

	template <typename T>
	class symbol
	{
	public:
		symbol(const size_t mp_address)
			: mp_object_(reinterpret_cast<T*>(mp_address))
		{
		}

		T* get() const
		{
			return reinterpret_cast<T*>((uint64_t)mp_object_);
		}

		operator T* () const
		{
			return this->get();
		}

		T* operator->() const
		{
			return this->get();
		}

	private:
		T* mp_object_;
	};

	void Cbuf_AddText(int controller, const char* text);
	void CL_KeyEvent(int localClientNum, int key, int down, unsigned int time);
	void Cmd_AddCommandInternal(const char* name, void(__cdecl* function)(), cmd_function_s* cmd);
	bool DB_IsXAssetDefault(XAssetType type, const char* name);
	void DB_EnumXAssetEntries(XAssetType type, std::function<void(XAssetEntryPoolEntry*)> callback, bool overrides);
	const char* DB_GetXAssetName(game::XAsset* asset);
	ScreenPlacement ScrPlace_GetViewPlacement();
	Font_s* R_RegisterFont(const char* font);
	Material* Material_RegisterHandle(const char* material);
	dvar_s* Dvar_FindVar(const char* dvarName);
	dvar_s* Dvar_RegisterVariant(const char* name, DvarType type, unsigned short flags,
		const char* description, int unknown, DvarValue value, DvarLimits domain);
	void Dvar_SetString(const char* dvarName, const char* value);
	// Parses text using the actual dvar type; native internal-source assignment.
	void Dvar_SetFromStringByName(const char* dvarName, const char* value);
	void GamerProfile_UpdateProfileFromDvars(int profileIndex, int updateState);
	void Live_UpdateClan(int object, const char* clan);

	unsigned int Scr_GetFunctionHandle(const char* filename, const char* funcHandle);
	void RemoveRefToObject(unsigned int obj);
	__int16 Scr_ExecThread(int handle);

	int Scr_LoadScript(const char* name);
	dvar_s* Dvar_RegisterBool(const char* name, bool value, int flags, const char* desc);

	unsigned int Scr_GetNumParam();
}

#include "symbols.hpp"
