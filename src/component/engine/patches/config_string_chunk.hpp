#pragma once
#include <cstddef>
#include <cstdio>

namespace config_string
{
	// The client tokenizes "<cmd> <index> <chunk>" and appends the last token.
	// Whitespace and comment markers at the start of that token are discarded
	// (QoS PC 1.1 103F4C80, KisakCOD Cmd_TokenizeStringInternal).
	constexpr bool lost_at_chunk_start(const char c)
	{
		return static_cast<unsigned char>(c) <= ' ' || c == '/';
	}

	// Length of the next chunk of a string that is too long for one command.
	inline int chunk_length(const char* value, const int sent, const int remaining, const int index)
	{
		char digits[16]{};
		const int capacity = 0x3FC - std::snprintf(digits, sizeof(digits), "%i", index);
		int limit = capacity;
		if (remaining <= capacity)
		{
			// The final chunk. Native only ends a transfer from its second
			// command onwards, so the first one must never hold everything.
			if (sent || remaining < 2)
				return capacity;
			limit = remaining - 1;
		}

		for (int length = limit; length > 0; --length)
		{
			if (!lost_at_chunk_start(value[sent + length]))
				return length;
		}
		return limit;
	}
}
