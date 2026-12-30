#pragma once

#include <string>

namespace qos
{

// SUQOS: DEVIATION - libraries that are in the exe, so that nothing else has to lie in the game folder. Writes one beside
// our configs, when it is not there yet or another version is, and gives the full path.
std::string Win_UnpackLibrary(const char *resourceName, const char *fileName);

} // namespace qos
