#pragma once

// The Client mod's loose files: scripts, game types and configs of players in folders beside the game.

#include <string>
#include <vector>

namespace qos
{

// The name is with slashes and in lower case. userraw comes first, then raw, consolation\menu, consolation and the game folder.
bool DB_ReadLooseFile(const std::string &name, std::string *text);
// The files of one kind in a folder of these places, without the extension: "scripts/mp/name".
std::vector<std::string> DB_FindLooseFiles(const std::string &folder, const std::string &extension);

} // namespace qos
