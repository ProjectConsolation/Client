#pragma once

#include <cstdint>

namespace qos
{

// The line in which the player types what he says to all or to his team.
void Message_AddCommands();      // chatmodepublic, chatmodeteam
void Message_Key(int32_t key);   // a key or a typed letter (K_CHAR_FLAG), with KEYCATCH_MESSAGE
void Con_DrawSay(int32_t x, int32_t y);

} // namespace qos
