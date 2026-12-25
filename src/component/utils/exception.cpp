#include <std_include.hpp>
#include "loader/component_loader.hpp"
#include <utils/io.hpp>
#include <utils/hook.hpp>
#include <utils/string.hpp>
#include <utils/thread.hpp>
#include <utils/flags.hpp>

#include <exception/minidump.hpp>
#include <filesystem>
#include "game/game.hpp"

namespace exception
{
    namespace
    {
        volatile LONG handling_exception = 0;
        volatile LONG writing_exit_dump = 0;
        utils::hook::detour set_unhandled_exception_filter_hook;
        decltype(&ExitProcess) exit_process_original = nullptr;
        decltype(&TerminateProcess) terminate_process_original = nullptr;

#ifdef DEBUG
        constexpr DWORD stack_buffer_overrun = 0xC0000409;
        constexpr auto report_gs_failure_terminate_return = 0x10138651;
        constexpr auto gs_exception_record_address = 0x10576DF8;
        constexpr auto gs_context_address = 0x10576E50;
#endif

        // Crash state. Fixed storage only: the crashed thread may own the heap lock.
        LPEXCEPTION_POINTERS crash_pointers = nullptr;
        DWORD crash_thread_id = 0;
        char crash_dump[MAX_PATH * 2]{};
        char crash_text[2048]{};
        HANDLE worker_thread = nullptr;
        HANDLE worker_wake = nullptr;
        HANDLE worker_done = nullptr;

        bool write_minidump(const LPEXCEPTION_POINTERS exceptioninfo, const char* kind,
            const DWORD thread_id, char (&filename)[MAX_PATH * 2])
        {
            SYSTEMTIME time{};
            GetLocalTime(&time);
            char name[128];
            wsprintfA(name, "consolation-%s-%s.%s-%04u-%02u-%02u-%02u-%02u-%02u.dmp", kind,
                VERSION_PRODUCT, VERSION_BUILD, time.wYear, time.wMonth, time.wDay,
                time.wHour, time.wMinute, time.wSecond);

            CreateDirectoryA("minidumps", nullptr);
            wsprintfA(filename, "minidumps\\%s", name);
            if (write_minidump_file(exceptioninfo, filename, thread_id)) return true;

            char temp_path[MAX_PATH]{};
            const auto length = GetTempPathA(ARRAYSIZE(temp_path), temp_path);
            if (length > 0 && length < ARRAYSIZE(temp_path))
            {
                wsprintfA(filename, "%sProject-%s", temp_path, name);
                if (write_minidump_file(exceptioninfo, filename, thread_id)) return true;
            }

            filename[0] = '\0';
            return false;
        }

        void describe_crash()
        {
            const auto* const record = crash_pointers->ExceptionRecord;
            const auto* const context = crash_pointers->ContextRecord;

            char location[MAX_PATH + 32] = "unknown module";
            HMODULE module{};
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                static_cast<LPCSTR>(record->ExceptionAddress), &module))
            {
                char path[MAX_PATH]{};
                GetModuleFileNameA(module, path, ARRAYSIZE(path) - 1);
                const auto* const slash = std::strrchr(path, '\\');
                wsprintfA(location, "%s+0x%lX", slash ? slash + 1 : path,
                    static_cast<DWORD>(static_cast<const char*>(record->ExceptionAddress)
                        - reinterpret_cast<const char*>(module)));
            }

            char access[64]{};
            if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)
            {
                const auto kind = record->ExceptionInformation[0];
                wsprintfA(access, " (%s 0x%08lX)", kind == 0 ? "reading" : kind == 1 ? "writing" : "executing",
                    static_cast<DWORD>(record->ExceptionInformation[1]));
            }

            wsprintfA(crash_text,
                "Project: Consolation %s.%s\r\nException: 0x%08lX%s%s\r\nAddress: 0x%08lX, %s\r\n"
                "EAX %08lX EBX %08lX ECX %08lX EDX %08lX\r\nESI %08lX EDI %08lX EBP %08lX ESP %08lX\r\n%s%s",
                VERSION_PRODUCT, VERSION_BUILD, record->ExceptionCode,
                record->ExceptionCode == EXCEPTION_STACK_OVERFLOW ? " (stack overflow)" : "", access,
                static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(record->ExceptionAddress)), location,
                context->Eax, context->Ebx, context->Ecx, context->Edx,
                context->Esi, context->Edi, context->Ebp, context->Esp,
                crash_dump[0] ? "Minidump: " : "The minidump could not be written.", crash_dump);
        }

        void copy_to_clipboard(const char* text)
        {
            if (!OpenClipboard(GetDesktopWindow())) return;
            EmptyClipboard();
            const auto size = std::strlen(text) + 1;
            if (auto* const memory = GlobalAlloc(GMEM_MOVEABLE, size))
            {
                auto* const target = GlobalLock(memory);
                if (target)
                {
                    std::memcpy(target, text, size);
                    GlobalUnlock(memory);
                }
                // The clipboard owns the memory once this succeeds.
                if (!target || !SetClipboardData(CF_TEXT, memory)) GlobalFree(memory);
            }
            CloseClipboard();
        }

        void hide_game_window()
        {
            const auto window = *game::main_window;
            if (!window || !IsWindow(window)) return;

            if (GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId())
            {
                // Never run the game's or Direct3D's window code after a crash.
                SetWindowLongPtrA(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(DefWindowProcA));
                ShowWindow(window, SW_HIDE);
            }
            else
            {
                ShowWindowAsync(window, SW_HIDE);
                Sleep(250);
            }
            // Leave exclusive fullscreen's display mode, or the message stays invisible.
            ChangeDisplaySettingsA(nullptr, 0);
        }

        void show_crash_dialog()
        {
            // Other threads keep running: a suspended one may own a lock MessageBox needs.
            ClipCursor(nullptr);
            for (int i = 0; i < 64 && ShowCursor(TRUE) < 0; ++i) {}

            static char message[ARRAYSIZE(crash_text) + 128];
            wsprintfA(message, "The game crashed.\r\n\r\n%s\r\n\r\nCopy these details to the clipboard?", crash_text);
            if (MessageBoxA(nullptr, message, "Project: Consolation ERROR",
                MB_ICONERROR | MB_YESNO | MB_TOPMOST | MB_SETFOREGROUND) == IDYES)
            {
                copy_to_clipboard(crash_text);
            }
        }

        // Handles stack overflows, where the crashed thread has too little stack left.
        // Other crashes stay on their own thread: a crash inside the heap owns the
        // heap lock, and only that thread can still enter it.
        DWORD WINAPI crash_worker(void*)
        {
            WaitForSingleObject(worker_wake, INFINITE);
            write_minidump(crash_pointers, "crash", crash_thread_id, crash_dump);
            describe_crash();
            SetEvent(worker_done);

            WaitForSingleObject(worker_wake, INFINITE);
            show_crash_dialog();
            TerminateProcess(GetCurrentProcess(), crash_pointers->ExceptionRecord->ExceptionCode);
            return 0;
        }

#ifdef DEBUG
        void write_exit_minidump(const DWORD code, void* const address)
        {
            if (InterlockedExchange(&writing_exit_dump, 1) != 0 || handling_exception != 0)
            {
                return;
            }

            CONTEXT context{};
            RtlCaptureContext(&context);

            EXCEPTION_RECORD record{};
            record.ExceptionCode = code;
            record.ExceptionAddress = address;

            EXCEPTION_POINTERS pointers{&record, &context};
            char dump_name[MAX_PATH * 2]{};
            write_minidump(&pointers, "exit", GetCurrentThreadId(), dump_name);
            const auto diagnostic = utils::string::va(
                "[exception] explicit process exit code=0x%08X caller=%p dump=%s\n",
                code, address, dump_name[0] ? dump_name : "<write failed>");
            OutputDebugStringA(diagnostic);
            std::printf("%s", diagnostic);
            std::fflush(stdout);
        }

        bool write_gs_failure_minidump(const DWORD code, void* const caller)
        {
            if (code != stack_buffer_overrun ||
                caller != reinterpret_cast<void*>(game::game_offset(report_gs_failure_terminate_return)))
            {
                return false;
            }

            if (InterlockedExchange(&writing_exit_dump, 1) != 0 || handling_exception != 0)
            {
                return true;
            }

            auto* const record = reinterpret_cast<EXCEPTION_RECORD*>(
                game::game_offset(gs_exception_record_address));
            auto* const context = reinterpret_cast<CONTEXT*>(game::game_offset(gs_context_address));
            EXCEPTION_POINTERS pointers{record, context};
            char dump_name[MAX_PATH * 2]{};
            write_minidump(&pointers, "gs-failure", GetCurrentThreadId(), dump_name);
            const auto diagnostic = utils::string::va(
                "[exception] /GS failure code=0x%08X address=%p eip=%p dump=%s\n",
                record->ExceptionCode, record->ExceptionAddress,
                reinterpret_cast<void*>(context->Eip),
                dump_name[0] ? dump_name : "<write failed>");
            OutputDebugStringA(diagnostic);
            std::printf("%s", diagnostic);
            std::fflush(stdout);
            return true;
        }

        DECLSPEC_NORETURN void WINAPI exit_process_stub(const UINT code)
        {
            write_exit_minidump(code, _ReturnAddress());
            exit_process_original(code);
        }

        BOOL WINAPI terminate_process_stub(const HANDLE process, const UINT code)
        {
            if (GetProcessId(process) == GetCurrentProcessId())
            {
                const auto caller = _ReturnAddress();
                if (!write_gs_failure_minidump(code, caller))
                {
                    write_exit_minidump(code, caller);
                }
            }

            return terminate_process_original(process, code);
        }
#endif

        bool is_harmless_error(const LPEXCEPTION_POINTERS exceptioninfo)
        {
            const auto code = exceptioninfo->ExceptionRecord->ExceptionCode;
            return code == STATUS_INTEGER_OVERFLOW || code == STATUS_FLOAT_OVERFLOW || code == STATUS_SINGLE_STEP;
        }

        LONG WINAPI exception_filter(const LPEXCEPTION_POINTERS exceptioninfo)
        {
            if (is_harmless_error(exceptioninfo))
            {
                return EXCEPTION_CONTINUE_EXECUTION;
            }

            if (InterlockedExchange(&handling_exception, 1) != 0)
            {
                TerminateProcess(GetCurrentProcess(), exceptioninfo->ExceptionRecord->ExceptionCode);
                return EXCEPTION_CONTINUE_SEARCH;
            }

            const auto code = exceptioninfo->ExceptionRecord->ExceptionCode;
            crash_pointers = exceptioninfo;
            crash_thread_id = GetCurrentThreadId();

            // The worker no longer exists when the crash happens during process exit.
            bool worker_ready = false;
            if (code == EXCEPTION_STACK_OVERFLOW && worker_thread && WaitForSingleObject(worker_thread, 0) == WAIT_TIMEOUT)
            {
                SetEvent(worker_wake);
                const HANDLE handles[] = {worker_done, worker_thread};
                const auto result = WaitForMultipleObjects(2, handles, FALSE, 20000);
                if (result == WAIT_TIMEOUT)
                {
                    // Stuck on a lock the crashed thread owns. Do not hang the game.
                    TerminateProcess(GetCurrentProcess(), code);
                }
                worker_ready = result == WAIT_OBJECT_0;
            }
            if (!worker_ready)
            {
                write_minidump(exceptioninfo, "crash", crash_thread_id, crash_dump);
                describe_crash();
            }

            hide_game_window();
            if (worker_ready)
            {
                SetEvent(worker_wake);
                WaitForSingleObject(worker_thread, INFINITE);
            }
            else
            {
                show_crash_dialog();
            }
            TerminateProcess(GetCurrentProcess(), code);

            return EXCEPTION_CONTINUE_SEARCH;
        }

        LPTOP_LEVEL_EXCEPTION_FILTER WINAPI set_unhandled_exception_filter_stub(
            const LPTOP_LEVEL_EXCEPTION_FILTER filter)
        {
            // The QoS PC 1.1 CRT clears the process filter before forwarding
            // abort, Watson, and /GS failures to UnhandledExceptionFilter, and
            // other modules install their own. Like IW4x, always keep ours.
            static_cast<void>(filter);
            const auto original = reinterpret_cast<decltype(&SetUnhandledExceptionFilter)>(
                set_unhandled_exception_filter_hook.get_original());
            return original(exception_filter);
        }

    }

    class component final : public component_interface
    {
    public:
        void post_load() override
        {
            // -bigminidumps adds global variables, -reallybigminidumps also code.
            const bool really_big = utils::flags::has_flag("reallybigminidumps");
            set_minidump_type(really_big || utils::flags::has_flag("bigminidumps"), really_big);

            worker_wake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
            worker_done = CreateEventA(nullptr, FALSE, FALSE, nullptr);
            if (worker_wake && worker_done)
                worker_thread = CreateThread(nullptr, 0, crash_worker, nullptr, 0, nullptr);
            // Room for the filter itself after a stack overflow on the main thread.
            ULONG stack_guarantee = 64 * 1024;
            SetThreadStackGuarantee(&stack_guarantee);

            SetUnhandledExceptionFilter(exception_filter);
            // kernel32 only forwards to kernelbase, which newer modules import
            // directly. Hooking kernel32 let them replace the filter unnoticed.
            auto* set_filter = reinterpret_cast<void*>(GetProcAddress(
                GetModuleHandleA("kernelbase.dll"), "SetUnhandledExceptionFilter"));
            if (!set_filter) set_filter = reinterpret_cast<void*>(SetUnhandledExceptionFilter);
            set_unhandled_exception_filter_hook.create(set_filter, set_unhandled_exception_filter_stub);

#ifdef DEBUG
            // QoS PC 1.1 imports used by engine-controlled shutdown paths.
            const auto exit_process_iat = reinterpret_cast<decltype(&ExitProcess)*>(
                game::game_offset(0x10476110));
            const auto terminate_process_iat = reinterpret_cast<decltype(&TerminateProcess)*>(
                game::game_offset(0x104761D8));
            exit_process_original = *exit_process_iat;
            terminate_process_original = *terminate_process_iat;
            utils::hook::set(exit_process_iat, exit_process_stub);
            utils::hook::set(terminate_process_iat, terminate_process_stub);
#endif

            constexpr auto message = "[exception] unhandled exception filter installed\n";
            OutputDebugStringA(message);
            std::printf("%s", message);
            std::fflush(stdout);
        }

        void pre_destroy() override
        {
#ifdef DEBUG
            if (exit_process_original)
            {
                utils::hook::set(game::game_offset(0x10476110), exit_process_original);
            }
            if (terminate_process_original)
            {
                utils::hook::set(game::game_offset(0x104761D8), terminate_process_original);
            }
#endif
        }
    };
}

REGISTER_COMPONENT(exception::component)
