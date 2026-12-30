#pragma once

#include <cstdint>

namespace qos
{

struct XZoneInfo;

void DB_ConnectHost(); // before the first zone
// Loads zones, waits for them and makes their Direct3D objects.
void DB_LoadZones(const XZoneInfo *zones, uint32_t count, bool localized);
void DB_LoadGraphicsZones(); // code_post_gfx_mp, common_mp and ui_mp
void DB_LoadLoadScreen(const char *map);
void DB_LoadMapZone(const char *map);

const char *DB_Localize(const char *reference); // null when there is no such text
const char *DB_ReadRawFile(const char *name);   // null when there is no such file

} // namespace qos
