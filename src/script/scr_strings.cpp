#include <universal/q_shared.h>
#include <qcommon/qcommon.h>
#include <script/scr_stringlist.h>

#include "scr_connect.h"

#include <database/zone/zone_stream.h>

namespace qos
{

void Scr_ShareStrings()
{
    ZoneStringTable table;
    table.intern = [](const char *string) { return SL_GetString_(string, 4, MT_TYPE_SCRIPT_STRING); };
    table.text = [](uint32_t string) { return SL_ConvertToString(string); };
    Zone_SetStringTable(table);
}

} // namespace qos
