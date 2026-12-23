#include "../src/component/engine/patches/config_string_chunk.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
	constexpr int weapon_files = 0x6CD;

	void check(const bool condition, const char* what)
	{
		if (!condition)
		{
			std::printf("FAILED: %s\n", what);
			std::exit(1);
		}
	}

	// Client side: leading whitespace of the last token is skipped.
	std::string received(const std::string& chunk)
	{
		const auto start = chunk.find_first_not_of(' ');
		return start == std::string::npos ? std::string{} : chunk.substr(start);
	}

	std::string transfer(const std::string& value, const bool fixed)
	{
		std::string result;
		bool ended = false;
		int remaining = static_cast<int>(value.size());
		for (int sent = 0; remaining > 0;)
		{
			const int length = fixed
				? config_string::chunk_length(value.c_str(), sent, remaining, weapon_files) : 0x3FC - 4;
			check(length > 0 && length <= 0x3FC - 4, "chunk fits the command");
			ended = sent && remaining <= length;
			result += received(value.substr(sent, length));
			sent += length;
			remaining -= length;
		}
		check(ended, "transfer is terminated");
		return result;
	}
}

int main()
{
	// Every alignment of a name list against the chunk boundary.
	bool stock_loses_separator = false;
	for (int padding = 1; padding <= 1100; ++padding)
	{
		std::string value(padding, 'p');
		for (int i = 0; i < 90; ++i)
			value += " gold_s1300_pump_mp_red_dot gold_m32_mp";
		stock_loses_separator |= transfer(value, false) != value;
		check(transfer(value, true) == value, "name list survives");
	}
	check(stock_loses_separator, "stock split reproduces the lost separator");

	// Lengths around the single-command limit, and runs of spaces.
	for (int length = 1000; length <= 3100; ++length)
	{
		const std::string value(length, 'x');
		check(transfer(value, true) == value, "unbroken string survives");
	}
	const auto spaced = std::string(1010, 'a') + std::string(12, ' ') + std::string(1500, 'b');
	check(transfer(spaced, true) == spaced, "run of spaces survives");
	std::puts("config string chunk tests passed");
}
