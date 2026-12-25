// QoS PC 1.1 R_LoadWorld compatibility boundary: ESI=name, EDI=checksum,
// no stack arguments (104436D0, callers 102C27F1 / 103037F8).
// Preserve native output registers/flags AND FP/SIMD state around observers.
// Kept separately so the exact shim can be compiled in a standalone ABI test.
__declspec(naked) void world_stub()
{
	__asm
	{
		pushfd
		pushad
		mov ebx, esp
		sub esp, 528
		and esp, 0FFFFFFF0h
		fxsave [esp]
		call invalidate_map_bloom
		fxrstor [esp]
		mov esp, ebx
		popad
		popfd
		// Retain the INPUT name independently of native return-register values.
		push esi
		call native_world
		call eax
		pushfd
		pushad
		mov ebx, esp
		sub esp, 528
		and esp, 0FFFFFFF0h
		fxsave [esp]
		push [ebx + 36]
		call after_world_loaded
		add esp, 4
		fxrstor [esp]
		mov esp, ebx
		popad
		popfd
		lea esp, [esp + 4]
		ret
	}
}
