#pragma once

#include <cstddef>
#include <cstdint>

namespace gfx
{

    void Host_Print(const char *fmt, ...);

    void Host_Warning(const char *fmt, ...);

    [[noreturn]] void Host_Error(const char *fmt, ...);

    int32_t Host_Milliseconds();

    bool Host_ReadFile(const char *name, const uint8_t **data, size_t *size);
    void Host_FreeFile(const uint8_t *data);
}
