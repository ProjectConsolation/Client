#pragma once

// Text helpers of the client game.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace qos
{

constexpr int32_t MAX_TOKEN_SIZE = 1024;

// Com_Parse, Com_ParseOnLine, Com_SkipRestOfLine: the next word of a text, "" at its end (or the end of the line).
// The result is valid until the next call.
const char *CG_ParseToken(const char **text);
const char *CG_ParseTokenOnLine(const char **text);
void CG_SkipRestOfLine(const char **text);

template <size_t N>
inline void CG_CopyString(char (&dest)[N], const char *source)
{
    strncpy_s(dest, N, source, _TRUNCATE);
}

// The arguments of the server command that runs. "" for one that is missing.
const char *CG_Argv(int32_t index);
int32_t CG_ArgvInt(int32_t index);
float CG_ArgvFloat(int32_t index);

} // namespace qos
