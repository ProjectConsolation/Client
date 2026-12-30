#include "win_library.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <windows.h>

namespace qos
{

static bool HasContents(const std::string &path, const void *data, size_t size)
{
    FILE *file = nullptr;
    if (fopen_s(&file, path.c_str(), "rb") || !file)
        return false;
    std::vector<char> contents(size + 1);
    const size_t read = fread(contents.data(), 1, contents.size(), file);
    fclose(file);
    return read == size && !memcmp(contents.data(), data, size);
}

std::string Win_UnpackLibrary(const char *resourceName, const char *fileName)
{
    const char *const folder = getenv("LOCALAPPDATA");
    const std::string path = std::string(folder ? folder : ".") + "\\SUQOS\\" + fileName;
    const HRSRC resource = FindResourceA(nullptr, resourceName, RT_RCDATA);
    const DWORD size = resource ? SizeofResource(nullptr, resource) : 0;
    const void *const data = resource ? LockResource(LoadResource(nullptr, resource)) : nullptr;
    if (!data || HasContents(path, data, size))
        return path;
    // Fails while another SUQOS has it loaded; what is there then is used.
    const HANDLE file = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE)
    {
        DWORD written;
        WriteFile(file, data, size, &written, nullptr);
        CloseHandle(file);
    }
    return path;
}

} // namespace qos
