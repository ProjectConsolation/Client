#include <std_include.hpp>
#include "minidump.hpp"

#include <DbgHelp.h>
#pragma comment(lib, "dbghelp.lib")

namespace exception
{
	namespace
	{
		// Same selection as IW4x's default minidump type, plus unloaded modules.
		constexpr int default_type = MiniDumpIgnoreInaccessibleMemory //
			| MiniDumpWithHandleData //
			| MiniDumpScanMemory //
			| MiniDumpWithProcessThreadData //
			| MiniDumpWithFullMemoryInfo //
			| MiniDumpWithThreadInfo //
			| MiniDumpWithUnloadedModules;

		int minidump_type = default_type;
	}

	void set_minidump_type(const bool globals, const bool code)
	{
		minidump_type = default_type | (globals ? MiniDumpWithDataSegs : 0) | (code ? MiniDumpWithCodeSegs : 0);
	}

	bool write_minidump_file(const LPEXCEPTION_POINTERS exceptioninfo, const char* filename,
		const DWORD thread_id)
	{
		// Write directly to disk: wtaf.dmp caught bad_alloc when the x86 exit
		// reporter tried to append an entire large dump to a string.
		const auto file_handle = CreateFileA(filename, GENERIC_WRITE | GENERIC_READ,
			FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file_handle == INVALID_HANDLE_VALUE) return false;

		MINIDUMP_EXCEPTION_INFORMATION info = {thread_id, exceptioninfo, FALSE};
		const bool written = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file_handle,
			static_cast<MINIDUMP_TYPE>(minidump_type), exceptioninfo ? &info : nullptr, nullptr, nullptr) != FALSE;
		const bool complete = written && FlushFileBuffers(file_handle) != FALSE;
		CloseHandle(file_handle);
		// Do not leave an empty or partial dump behind, for example on a full disk.
		if (!complete) DeleteFileA(filename);
		return complete;
	}
}
