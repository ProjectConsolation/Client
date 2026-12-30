#include "sf_local.h"

#include "database/zone/load_menu.h"
#include "database/zone/zone_registry.h"
#include "ui/gfx/gfx_host.h"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace gfx
{

using namespace qos;

static std::string Format(const char *fmt, va_list args)
{
    char text[4096];
    vsnprintf(text, sizeof(text), fmt, args);
    return std::string(text) + "\n";
}

void Host_Print(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const std::string text = Format(fmt, args);
    va_end(args);
    g_sfHost.print(SF_CHANNEL_UI, text.c_str());
}

void Host_Warning(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const std::string text = Format(fmt, args);
    va_end(args);
    g_sfHost.printWarning(SF_CHANNEL_UI, text.c_str());
}

void Host_Error(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const std::string text = Format(fmt, args);
    va_end(args);
    g_sfHost.error(text.c_str());
    abort();
}

int32_t Host_Milliseconds()
{
    return g_sfHost.milliseconds();
}

static bool ReadLooseFile(const std::string &path, const uint8_t **data, size_t *size)
{
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
        return false;
    fseek(file, 0, SEEK_END);
    const long length = ftell(file);
    fseek(file, 0, SEEK_SET);
    uint8_t *contents = length > 0 ? new uint8_t[(size_t)length + 1] : nullptr;
    const bool complete = contents && fread(contents, 1, (size_t)length, file) == (size_t)length;
    fclose(file);
    if (!complete)
    {
        delete[] contents;
        return false;
    }
    contents[length] = 0;
    *data = contents;
    *size = (size_t)length;
    return true;
}

// SUQOS: DEVIATION - the DLL asks the zones first and then the disk, relative to the game folder and not to main
// (SFFileOpener, 0x10002120). The 53 stock movies that are in both places are the same.
bool Host_ReadFile(const char *name, const uint8_t **data, size_t *size)
{
    const std::string game = g_sfHost.gameFolder();
    if (g_sfHost.useConsolationMovies() && ReadLooseFile(game + "\\consolation\\" + name, data, size))
        return true;
    if (ReadLooseFile(game + "\\main\\" + name, data, size))
        return true;
    const RawFile *rawFile = (const RawFile *)DB_FindXAssetHeader(ASSET_TYPE_RAWFILE, name, false);
    if (!rawFile || rawFile->len <= 0)
        return false;
    uint8_t *contents = new uint8_t[(size_t)rawFile->len + 1];
    memcpy(contents, rawFile->buffer, (size_t)rawFile->len);
    contents[rawFile->len] = 0;
    *data = contents;
    *size = (size_t)rawFile->len;
    return true;
}

void Host_FreeFile(const uint8_t *data)
{
    delete[] data;
}

} // namespace gfx
