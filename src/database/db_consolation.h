#pragma once

// The files of the Client mod (Project Consolation) in <game>\consolation: its zones, movies and scripts. They are
// read where they are. fs_consolation 0 gives the stock game.

namespace qos
{

bool DB_UsesConsolation(); // from the first call on it stays as it is: needs a restart
void DB_LoadConsolationZones(); // after common_mp and ui_mp
// Changes that the mod makes to menus of common_mp. After every load.
void DB_AdjustConsolationMenus();
// What the mod reads in place of a raw file. Null: the file itself.
const void *DB_FindConsolationRawFile(const char *name);

} // namespace qos
