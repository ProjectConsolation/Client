#pragma once

#include <Windows.h>
#include <DbgHelp.h>
#include <cstdio>

#pragma comment(lib, "dbghelp.lib")

// Ends the process if quitting gets stuck, and records where it was stuck in
// minidumps/quit-hang.log and quit-hang.dmp (small, overwritten each time).
namespace quit_watchdog
{
	constexpr DWORD timeout_ms = 15000;
	constexpr DWORD dump_timeout_ms = 5000;
	inline const char* volatile stage = "stopping async callbacks";

	inline DWORD WINAPI write_dump(void*)
	{
		const auto file = CreateFileA("minidumps\\quit-hang.dmp", GENERIC_WRITE, 0, nullptr,
			CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE) return 1;
		MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
			static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules),
			nullptr, nullptr, nullptr);
		CloseHandle(file);
		return 0;
	}

	inline DWORD WINAPI run(void*)
	{
		Sleep(timeout_ms);
		// Plain Win32 only: the stuck thread may own the heap or CRT locks.
		char text[160];
		const auto length = wsprintfA(text, "Quit was stuck for %lu seconds. Stage: %s\r\n",
			timeout_ms / 1000, stage);
		CreateDirectoryA("minidumps", nullptr);
		const auto file = CreateFileA("minidumps\\quit-hang.log", GENERIC_WRITE, FILE_SHARE_READ, nullptr,
			CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file != INVALID_HANDLE_VALUE)
		{
			DWORD written{};
			WriteFile(file, text, static_cast<DWORD>(length), &written, nullptr);
			CloseHandle(file);
		}
		// The dump can block on the same lock as the quit, so it gets its own thread.
		if (const auto dump = CreateThread(nullptr, 0, write_dump, nullptr, 0, nullptr))
			WaitForSingleObject(dump, dump_timeout_ms);
		TerminateProcess(GetCurrentProcess(), 0);
		return 0;
	}

	inline void start()
	{
		// The thread runs code from this module until the process is gone.
		HMODULE self{};
		if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
			reinterpret_cast<LPCSTR>(&run), &self)) return;
		if (const auto thread = CreateThread(nullptr, 0, run, nullptr, 0, nullptr)) CloseHandle(thread);
	}
}
