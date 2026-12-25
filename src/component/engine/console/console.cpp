#include <std_include.hpp>

#include "component/utils/resources.hpp"
#include "loader/component_loader.hpp"

#include "console.hpp"
#include "game_console.hpp"
#include "component/utils/scheduler.hpp"

#include "game/game.hpp"

#include <utils/hook.hpp>
#include <utils/io.hpp>
#include <utils/string.hpp>
#include <utils/thread.hpp>
#include <utils/flags.hpp>

#define OUTPUT_HANDLE GetStdHandle(STD_OUTPUT_HANDLE)

#ifndef VERSION_BUILD
#define VERSION_BUILD "0"
#endif

namespace console
{
	namespace
	{
		utils::hook::detour printf_hook;
		utils::hook::detour com_printf_hook;
		utils::hook::detour com_error_hook;

		std::recursive_mutex print_mutex;
		std::mutex log_mutex;
		bool log_initialized = false;
		std::string log_path;
		HANDLE log_file = INVALID_HANDLE_VALUE;
		thread_local bool skip_dispatch_log = false;

		std::vector<std::filesystem::path> get_log_paths()
		{
			const auto filename = utils::flags::has_flag("offline_test")
				? "console-offline-test-" + std::to_string(GetCurrentProcessId()) + "-"
					+ std::to_string(GetTickCount64()) + ".log" : std::string("console.log");
			std::vector<std::filesystem::path> paths{};
			paths.emplace_back(std::filesystem::current_path() / "consolation" / filename);

			if (const auto* local_app_data = std::getenv("LOCALAPPDATA"))
			{
				paths.emplace_back(std::filesystem::path(local_app_data) / "Project-Consolation" / filename);
			}

			if (const auto* temp = std::getenv("TEMP"))
			{
				paths.emplace_back(std::filesystem::path(temp) / ("Project-Consolation-" + filename));
			}

			return paths;
		}

		void write_log(const std::string& message)
		{
			std::lock_guard _0(log_mutex);

			if (!log_initialized)
			{
				for (const auto& path : get_log_paths())
				{
					const auto path_string = path.string();
					if (utils::io::write_file(path_string, "", false))
					{
						log_path = path_string;
						break;
					}
				}

				log_initialized = true;

				if (log_path.empty())
				{
					OutputDebugStringA("console: failed to open console.log\n");
					return;
				}

				utils::io::write_file(log_path, utils::string::va("console: logging to %s\n", log_path.c_str()), true);

				// Kept open until the process ends. Reopening the file for every line stalled
				// the main thread whenever a menu saved the profile and printed its contents.
				// WriteFile is unbuffered, so the log is still complete after a crash.
				log_file = CreateFileA(log_path.c_str(), FILE_APPEND_DATA,
					FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
					FILE_ATTRIBUTE_NORMAL, nullptr);
			}

			if (log_file == INVALID_HANDLE_VALUE)
			{
				return;
			}

			const auto write = [](const std::string& text)
			{
				DWORD written{};
				WriteFile(log_file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
			};
			if (message.empty() || message.back() != '\n')
			{
				write(message + "\n");
			}
			else
			{
				write(message);
			}
		}

		std::string build_display_version()
		{
			std::string short_hash = GIT_HASH;
			if (short_hash.size() > 7)
			{
				short_hash.resize(7);
			}

			std::string version = std::string(VERSION_PRODUCT) + "(" + VERSION_BUILD + ")";

#ifdef DEBUG
			version += "-dbg-";
#else
			version += "-nightly-";
#endif

			version += short_hash;

			if (GIT_DIRTY)
			{
				version += "-dirty";
			}

			return version;
		}

		std::string normalize_build_date(const char* raw_date)
		{
			if (!raw_date)
			{
				return {};
			}

			std::string date = raw_date;
			while (date.find("  ") != std::string::npos)
			{
				date.replace(date.find("  "), 2, " ");
			}

			return date;
		}

		struct
		{
			std::atomic_bool kill{false};
			// Keep thread cleanup explicit. A joinable static std::thread calls
			// std::terminate when DLL teardown bypasses component cleanup.
			std::thread* thread{};
			HANDLE kill_event;
			DWORD thread_id{};
			char buffer[512]{};
			int cursor;
			std::int32_t history_index = -1;
			std::deque<std::string> history{};
		} con{};

		bool game_window_closed()
		{
			// Native dedicated transition may destroy the render window. The
			// server/console lifetime is independent; quit still uses its boundary.
			if (utils::flags::has_flag("dedicated")) return false;
			static bool saw_game_window = false;
			static auto window_missing_since = std::chrono::steady_clock::time_point{};

			const auto hwnd = *game::main_window;
			if (hwnd && IsWindow(hwnd))
			{
				saw_game_window = true;
				window_missing_since = {};
				return false;
			}

			if (!saw_game_window)
			{
				return false;
			}

			if (window_missing_since == std::chrono::steady_clock::time_point{})
			{
				window_missing_since = std::chrono::steady_clock::now();
				return false;
			}

			return (std::chrono::steady_clock::now() - window_missing_since) > std::chrono::seconds(3);
		}

		void set_cursor_pos(int x)
		{
			CONSOLE_SCREEN_BUFFER_INFO info{};
			GetConsoleScreenBufferInfo(OUTPUT_HANDLE, &info);
			info.dwCursorPosition.X = static_cast<short>(x);
			SetConsoleCursorPosition(OUTPUT_HANDLE, info.dwCursorPosition);
		}

		void show_cursor(const bool show)
		{
			CONSOLE_CURSOR_INFO info{};
			GetConsoleCursorInfo(OUTPUT_HANDLE, &info);
			info.bVisible = show;
			SetConsoleCursorInfo(OUTPUT_HANDLE, &info);
		}

		template <typename... Args>
		int invoke_printf(const char* fmt, Args&&... args)
		{
			if (!printf_hook.get_original())
			{
				return std::printf(fmt, std::forward<Args>(args)...);
			}

			return printf_hook.invoke<int>(fmt, std::forward<Args>(args)...);
		}

		std::string format(va_list* ap, const char* message)
		{
			static thread_local char buffer[0x1000];

			const auto count = vsnprintf_s(buffer, _TRUNCATE, message, *ap);
			if (count < 0)
			{
				return {};
			}

			return { buffer, static_cast<size_t>(count) };
		}

		uint8_t get_attribute(const int type)
		{
			switch (type)
			{
			case con_type_info:
				return 7; // white
			case con_type_warning:
				return 6; // yellow
			case con_type_error:
				return 4; // red
			case con_type_debug:
				return 3; // cyan
			}

			return 7;
		}

		bool has_bracketed_prefix(const std::string_view message)
		{
			if (message.size() < 3 || message.front() != '['
				|| !std::isalpha(static_cast<unsigned char>(message[1])))
			{
				return false;
			}

			const auto closing = message.find(']');
			return closing != std::string_view::npos && closing <= 64
				&& message.find_first_of("\r\n") > closing;
		}

		std::string build_input_prompt()
		{
			std::string revision = VERSION_BUILD;
			while (revision.size() > 1 && revision.front() == '0')
			{
				revision.erase(revision.begin());
			}

			return "CSL (r" + revision + ") > ";
		}

		void set_input_cursor_pos()
		{
			set_cursor_pos(static_cast<int>(build_input_prompt().size()) + con.cursor);
		}

		void update()
		{
			std::lock_guard _0(print_mutex);

			show_cursor(false);
			set_cursor_pos(0);
			SetConsoleTextAttribute(OUTPUT_HANDLE, get_attribute(con_type_error));
			invoke_printf("CSL");
			SetConsoleTextAttribute(OUTPUT_HANDLE, get_attribute(con_type_info));
			const auto prompt = build_input_prompt();
			invoke_printf("%s", prompt.c_str() + 3);
			invoke_printf("%s", con.buffer);
			set_input_cursor_pos();
			show_cursor(true);
		}

		void clear_output()
		{
			std::lock_guard _0(print_mutex);

			show_cursor(false);
			set_cursor_pos(0);

			const auto line_length = build_input_prompt().size() + std::strlen(con.buffer);
			for (size_t i = 0; i < line_length; i++)
			{
				invoke_printf(" ");
			}

			set_input_cursor_pos();
			show_cursor(true);
		}

		int dispatch_message(const int type, const std::string& message)
		{
			std::lock_guard _0(print_mutex);
			if (!skip_dispatch_log)
			{
				write_log(message);
			}

			game_console::append_output(message);

			clear_output();
			set_cursor_pos(0);

			const auto display_type = type == con_type_info && has_bracketed_prefix(message)
				? con_type_debug : type;
			SetConsoleTextAttribute(OUTPUT_HANDLE, get_attribute(display_type));
			const auto res = invoke_printf("%s", message.data());
			SetConsoleTextAttribute(OUTPUT_HANDLE, get_attribute(con_type_info));

			if (message.size() <= 0 || message[message.size() - 1] != '\n')
			{
				invoke_printf("\n");
			}

			update();
			return res;
		}

		int dispatch_split_debug_message(const std::string& message)
		{
			std::lock_guard _0(print_mutex);
			if (!skip_dispatch_log)
			{
				write_log("debug:" + message);
			}

			game_console::append_output(message);

			clear_output();
			set_cursor_pos(0);

			SetConsoleTextAttribute(OUTPUT_HANDLE, get_attribute(con_type_error));
			const auto prefix_res = invoke_printf("debug:");
			SetConsoleTextAttribute(OUTPUT_HANDLE, get_attribute(con_type_warning));
			const auto body_res = invoke_printf("%s", message.c_str());
			SetConsoleTextAttribute(OUTPUT_HANDLE, get_attribute(con_type_info));

			if (message.empty() || message.back() != '\n')
			{
				invoke_printf("\n");
			}

			update();
			return prefix_res + body_res;
		}

		void clear()
		{
			std::lock_guard _0(print_mutex);

			clear_output();
			strncpy_s(con.buffer, "", sizeof(con.buffer));

			con.cursor = 0;
			set_cursor_pos(0);
		}

		size_t get_max_input_length()
		{
			CONSOLE_SCREEN_BUFFER_INFO info{};
			GetConsoleScreenBufferInfo(OUTPUT_HANDLE, &info);
			const auto columns = static_cast<size_t>(info.srWindow.Right - info.srWindow.Left - 1);
			const auto prompt_length = build_input_prompt().size();
			const auto input_columns = columns > prompt_length ? columns - prompt_length : 0;
			return std::min(input_columns, sizeof(con.buffer));
		}

		void handle_resize()
		{
			clear();
			update();
		}

		void handle_input(const INPUT_RECORD record)
		{
			if (record.EventType == WINDOW_BUFFER_SIZE_EVENT)
			{
				handle_resize();
				return;
			}

			if (record.EventType != KEY_EVENT || !record.Event.KeyEvent.bKeyDown)
			{
				return;
			}

			std::lock_guard _0(print_mutex);

			const auto key = record.Event.KeyEvent.wVirtualKeyCode;
			switch (key)
			{
			case VK_UP:
			{
				if (++con.history_index >= static_cast<int>(con.history.size()))
				{
					con.history_index = static_cast<int>(con.history.size()) - 1;
				}

				clear();

				if (con.history_index != -1)
				{
					strncpy_s(con.buffer, con.history.at(con.history_index).data(), sizeof(con.buffer));
					con.cursor = static_cast<int>(strlen(con.buffer));
				}

				update();
				break;
			}
			case VK_DOWN:
			{
				if (--con.history_index < -1)
				{
					con.history_index = -1;
				}

				clear();

				if (con.history_index != -1)
				{
					strncpy_s(con.buffer, con.history.at(con.history_index).data(), sizeof(con.buffer));
					con.cursor = static_cast<int>(strlen(con.buffer));
				}

				update();
				break;
			}
			case VK_LEFT:
			{
				if (con.cursor > 0)
				{
					con.cursor--;
					set_input_cursor_pos();
				}

				break;
			}
			case VK_RIGHT:
			{
				if (con.cursor < static_cast<int>(std::strlen(con.buffer)))
				{
					con.cursor++;
					set_input_cursor_pos();
				}

				break;
			}
			case VK_RETURN:
			{
				if (con.history_index != -1)
				{
					const auto itr = con.history.begin() + con.history_index;

					if (*itr == con.buffer)
					{
						con.history.erase(con.history.begin() + con.history_index);
					}
				}

				if (con.buffer[0])
				{
					con.history.push_front(con.buffer);
				}

				if (con.history.size() > 10)
				{
					con.history.erase(con.history.begin() + 10);
				}

				con.history_index = -1;

				game::Cbuf_AddText(0, utils::string::va("%s\n", con.buffer));

				con.cursor = 0;

				clear_output();
				set_cursor_pos(0);
				SetConsoleTextAttribute(OUTPUT_HANDLE, get_attribute(con_type_info));
				write_log(utils::string::va("]%s\n", con.buffer));
				invoke_printf("]%s\r\n", con.buffer);
				SetConsoleTextAttribute(OUTPUT_HANDLE, get_attribute(con_type_info));
				strncpy_s(con.buffer, "", sizeof(con.buffer));
				update();
				break;
			}
			case VK_BACK:
			{
				if (con.cursor <= 0)
				{
					break;
				}

				clear_output();

				std::memmove(con.buffer + con.cursor - 1, con.buffer + con.cursor,
					strlen(con.buffer) + 1 - con.cursor);
				con.cursor--;

				update();
				break;
			}
			case VK_ESCAPE:
			{
				con.cursor = 0;
				clear_output();
				strncpy_s(con.buffer, "", sizeof(con.buffer));
				update();
				break;
			}
			default:
			{
				const auto c = record.Event.KeyEvent.uChar.AsciiChar;
				if (!c)
				{
					break;
				}

				if (std::strlen(con.buffer) + 1 >= get_max_input_length())
				{
					break;
				}

				std::memmove(con.buffer + con.cursor + 1,
					con.buffer + con.cursor, std::strlen(con.buffer) + 1 - con.cursor);
				con.buffer[con.cursor] = c;
				con.cursor++;

				update();
				break;
			}
			}
		}

		int __cdecl printf_stub(const char* fmt, ...)
		{
			va_list ap;
			va_start(ap, fmt);
			const auto result = format(&ap, fmt);
			va_end(ap);

			if (has_bracketed_prefix(result))
			{
				game::CL_ConsolePrint(0, 6, result.c_str(), 0, 0, 0);
				return dispatch_message(con_type_info, result);
			}

			write_log(result);
			game_console::append_output(result);
			game::CL_ConsolePrint(0, 6, result.c_str(), 0, 0, 0);

			return invoke_printf("%s", result.data()); // return the status of normal printf, which is what we are hooking
		}

		void com_printf_stub(int channel, const char* fmt, ...)
		{
			va_list ap;
			va_start(ap, fmt);
			const auto result = format(&ap, fmt);
			va_end(ap);

			write_log(result);

			if (com_printf_hook.get_original())
			{
				com_printf_hook.invoke<void>(channel, "%s", result.c_str());
			}

			skip_dispatch_log = true;

			if (result.rfind("^1debug:^3 ", 0) == 0)
			{
				dispatch_split_debug_message(result.substr(10));
				skip_dispatch_log = false;
				return;
			}

			int type = con_type_info;
			std::string_view rv(result);

			if (rv.starts_with("^1"))      type = con_type_error;
			else if (rv.starts_with("^3")) type = con_type_warning;
			else if (rv.starts_with("^5")) type = con_type_debug;

			std::string display = (type != con_type_info)
				? std::string(rv.substr(2))
				: std::string(rv);

			// Keyword overrides ? error
			static constexpr const char* error_substrings[] = {
				"Unable to", "Couldn't reset", "nat type is Strict"
			};
			for (const char* s : error_substrings)
				if (utils::string::string_contains(result, s))
				{
					type = con_type_error; break;
				}

			// Keyword overrides ? warning
			static constexpr const char* warning_substrings[] = {
				"Unable to", "Missing asset", "Couldn't find", "Unknown command",
				"is read only", "is not a valid value", "is write protected",
				"already defined", "Adding channel:", "Hiding channel:",
				"will use the shock", "WARNING:", "nat type is Moderate"
			};
			for (const char* s : warning_substrings)
				if (utils::string::string_contains(result, s))
				{
					type = con_type_warning; break;
				}

			// Keyword overrides ? debug
			static constexpr const char* debug_substrings[] = {
				"GamerProfile_LogInProfile took", "connection status has changed",
				"signed in to live", "Reading profile", "Loaded zone",
				"Loading fastfile", "nat type is Open", "LOADING...",
				"xuid", "execing"
			};
			for (const char* s : debug_substrings)
				if (utils::string::string_contains(result, s))
				{
					type = con_type_debug; break;
				}

			// Velocity debug ? only dispatch if dvar is enabled
			if (utils::string::string_contains(result, "Velocity change:"))
			{
				auto g_debugVelocity = game::Dvar_FindVar("g_debugVelocity");
				if (g_debugVelocity && g_debugVelocity->current.enabled)
					dispatch_message(con_type_debug, result);
				skip_dispatch_log = false;
				return;
			}

			// XUserReadProfileSettings ? suppress repeated spam
			if (utils::string::string_contains(result, "XUserReadProfileSettings"))
			{
				static bool xsignin = false;
				if (!xsignin)
				{
					xsignin = true;
					dispatch_message(con_type_debug, "Reading XUserProfileSettings");
					if (!utils::string::string_contains(result, "took 0ms"))
						dispatch_message(con_type_debug, result);
				}
				skip_dispatch_log = false;
				return;
			}

			dispatch_message(type, display);
			skip_dispatch_log = false;
		}

		void com_error_stub(const int source, const int line, const int code, char* fmt, ...)
		{
			std::string result = "<null format>";
			if (fmt)
			{
				va_list ap;
				va_start(ap, fmt);
				result = format(&ap, fmt);
				va_end(ap);
			}

			const auto* const source_name = source
				? reinterpret_cast<const char*>(source)
				: "<null>";
			const auto diagnostic = std::format(
				"[Com_Error] source={} (0x{:08X}), line={}, code={}: {}\n",
				source_name, static_cast<unsigned int>(source), line, code, result);
			write_log(diagnostic);
			OutputDebugStringA(diagnostic.c_str());

			if (com_error_hook.get_original())
			{
				com_error_hook.invoke<void>(source, line, code,
					const_cast<char*>("%s"), result.c_str());
			}
		}

		/*
		utils::hook::detour compiler_error_2_hook;

		void compiler_error_2_stub(int a1, const char* fmt, ...)
		{
			fmt = utils::string::va("^1%s", fmt);
			compiler_error_2_hook.invoke<void>(a1, "%s", fmt);
		}
		*/

		/*
		void com_printf_error(int channel, const char* message)
		{
			message = utils::string::va("^1%s", message);
			utils::hook::invoke<void>(0x431D10, channel, message);
		}

		void print_prev_code_pos_errors(int print_dest, const char* unk, bool unk2)
		{
			utils::hook::set<const char*>(0x47F1DD + 1, "^1script runtime warning: potential infinite loop in script.\n");
			utils::hook::set<const char*>(0x476931 + 1, "^1<frozen thread>\n");
			utils::hook::set<const char*>(0x476972 + 1, "^1@ %d\n");
			utils::hook::set<const char*>(0x4769CF + 1, "^1%s\n\n");
			utils::hook::set<const char*>(0x4769F0 + 1, "^1<removed thread>\n");
			utils::hook::invoke<void>(0x476920, print_dest, unk, unk2);
		}

		void print_prev_code_pos_warnings(int print_dest, const char* unk, bool unk2)
		{
			utils::hook::set<const char*>(0x47F1DD + 1, "^3script runtime warning: potential infinite loop in script.\n");
			utils::hook::set<const char*>(0x476931 + 1, "^3<frozen thread>\n");
			utils::hook::set<const char*>(0x476972 + 1, "^3@ %d\n");
			utils::hook::set<const char*>(0x4769CF + 1, "^3%s\n\n");
			utils::hook::set<const char*>(0x4769F0 + 1, "^3<removed thread>\n");
			utils::hook::invoke<void>(0x476920, print_dest, unk, unk2);
		}
		*/
	}

	void print(const int type, const char* fmt, ...)
	{
		va_list ap;
		va_start(ap, fmt);
		const auto result = format(&ap, fmt);
		va_end(ap);

		dispatch_message(type, result);
	}

	bool match_compare(const std::string& input, const std::string& text, const bool exact)
	{
		if (exact && text == input) return true;
		if (!exact && text.find(input) != std::string::npos) return true;
		return false;
	}

	void showDevConsole()
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(500));

		game::Sys_ShowConsole();

		MSG message;
		while (GetMessageA(&message, 0, 0, 0))
		{
			TranslateMessage(&message);
			DispatchMessageA(&message);
		}
	}

	class component final : public component_interface
	{
	public:
		component()
		{
			AllocConsole();
			AttachConsole(GetCurrentProcessId());

			freopen_s((FILE**)stdin, "CONIN$", "r", stdin);
			freopen_s((FILE**)stderr, "CONOUT$", "w", stderr);
			freopen_s((FILE**)stdout, "CONOUT$", "w", stdout);

			ShowWindow(GetConsoleWindow(), SW_HIDE);
		}

		void post_load() override
		{
			// redirect console output to our console
			printf_hook.create(printf, printf_stub);
//#ifndef DEBUG
			com_printf_hook.create(game::game_offset(0x103F6400), com_printf_stub);
			com_error_hook.create(game::Com_Error, com_error_stub);
//#endif
// 
			// setup external console
			ShowWindow(GetConsoleWindow(), SW_SHOW);

			std::string title = std::string("Project: Consolation [")
				+ build_display_version()
				+ " | "
				+ normalize_build_date(__DATE__)
				+ " "
				+ __TIME__
				+ "] - Console";

			SetConsoleTitleA(title.c_str());
			resources::apply_window_icon(GetConsoleWindow());

			con.kill_event = CreateEvent(NULL, TRUE, FALSE, NULL);

			con.kill = false;
			con.thread = new std::thread(utils::thread::create_named_thread("Console", []()
			{
				con.thread_id = GetCurrentThreadId();
				MSG msg{};
				PeekMessageA(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

				const auto handle = GetStdHandle(STD_INPUT_HANDLE);
				HANDLE handles[2] = {handle, con.kill_event};

				INPUT_RECORD record{};
				DWORD num_events{};

				while (!con.kill)
				{
					if (game_window_closed())
					{
						return;
					}

					const auto result = MsgWaitForMultipleObjects(2, handles, FALSE, 100, QS_ALLINPUT);
					if (con.kill || game_window_closed())
					{
						return;
					}

					switch (result)
					{
					case WAIT_OBJECT_0:
					{
						if (!ReadConsoleInput(handle, &record, 1, &num_events) || num_events == 0)
						{
							break;
						}

						handle_input(record);
						break;
					}
					case WAIT_OBJECT_0 + 1:
					{
						return;
					}
					case WAIT_OBJECT_0 + 2:
					{
						while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE))
						{
							if (msg.message == WM_QUIT || msg.message == WM_CLOSE || msg.message == WM_DESTROY)
							{
								game::Cbuf_AddText(0, "quit\n");
								continue;
							}

							TranslateMessage(&msg);
							DispatchMessage(&msg);
						}
						break;
					}
					case WAIT_TIMEOUT:
					default:
						break;
					}
				}
			}));
		}

		void pre_destroy() override
		{
			printf_hook.clear();
			com_printf_hook.clear();
			com_error_hook.clear();

			con.kill = true;
			if (con.kill_event)
			{
				SetEvent(con.kill_event);
			}

			if (con.thread_id != 0)
			{
				PostThreadMessageA(con.thread_id, WM_QUIT, 0, 0);
			}

			const auto console_thread = std::exchange(con.thread, nullptr);
			if (console_thread && console_thread->joinable())
			{
				CancelSynchronousIo(static_cast<HANDLE>(console_thread->native_handle()));
				console_thread->join();
			}
			delete console_thread;

			ShowWindow(GetConsoleWindow(), SW_HIDE);
			FreeConsole();

			if (con.kill_event)
			{
				CloseHandle(con.kill_event);
				con.kill_event = nullptr;
			}

			con.thread_id = 0;
		}
	};
}

REGISTER_COMPONENT(console::component)
