// What the zone loader asks of its program, for checkers that have nothing special to do here.
#include <database/zone/zone_assets.h>

#include <cstdarg>
#include <stdexcept>

namespace qos
{

void Zone_Error(const char *fmt, ...)
{
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    throw std::runtime_error(text);
}

void DB_SetDumpFunction(XAssetType, DumpFn) {}

} // namespace qos
