#pragma once

// A file with what a check program put into some functions and got out of them, for doing the same in the DLL's own code
// (work/agent_motion/*.py). Only for the check programs.
// Chunks of a name of four letters, a size and the bytes. Structs are written as they are in memory.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

namespace qos
{

struct RecordFile
{
    FILE *file = nullptr;

    void OpenFile(const char *name)
    {
        file = std::fopen(name, "wb");
        if (!file)
            throw std::runtime_error(std::string("cannot write ") + name);
    }

    void Write(const char *name, const void *data, size_t size) const
    {
        const uint32_t length = (uint32_t)size;
        std::fwrite(name, 4, 1, file);
        std::fwrite(&length, 4, 1, file);
        if (size)
            std::fwrite(data, size, 1, file);
    }

    void WriteString(const char *text) const
    {
        const char *const safe = text ? text : "";
        Write("TEXT", safe, std::strlen(safe) + 1);
    }

    // The place of an array in memory, the size of an entry, the array. For the pointers into it.
    template <typename T> void WriteArray(const T *data, size_t count) const
    {
        const uint64_t place[2] = { (uint64_t)data, sizeof(T) };
        Write("CARR", place, sizeof(place));
        Write("CDAT", data, count * sizeof(T));
    }
};

} // namespace qos
