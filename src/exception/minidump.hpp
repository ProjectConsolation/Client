#pragma once

namespace exception
{
	// Small dumps by default. Globals and code make them about 100 MB larger.
	void set_minidump_type(bool globals, bool code);
	// Does not use the heap: the crashed thread may own its lock.
	bool write_minidump_file(LPEXCEPTION_POINTERS exceptioninfo, const char* filename,
		DWORD thread_id = GetCurrentThreadId());
}
