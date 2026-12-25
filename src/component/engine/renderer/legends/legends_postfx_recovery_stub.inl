// QoS PC 103BDE40: no arguments, AL=0 while still lost, AL=1 after full
// recovery/world reload/model recreation. Preserve all original output state.
__declspec(naked) void recovery_stub()
{
	__asm
	{
		pushfd
		pushad
		mov ebx, esp
		sub esp, 528
		and esp, 0FFFFFFF0h
		fxsave [esp]
		call before_device_recovery
		fxrstor [esp]
		mov esp, ebx
		popad
		popfd
		call native_recovery
		call eax
		pushfd
		pushad
		mov ebx, esp
		sub esp, 528
		and esp, 0FFFFFFF0h
		fxsave [esp]
		push [ebx + 28]
		call after_device_recovery
		add esp, 4
		fxrstor [esp]
		mov esp, ebx
		popad
		popfd
		ret
	}
}
