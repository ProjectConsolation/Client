#pragma once

#include <string>
#include <utility>
#include <vector>

namespace qos
{

// After the configs and before the renderer. Needs configuration_mp and cmd_readRawFile.
void Com_Configure();
// The names and values that configure_mp.csv has for this graphics card. jb_mp_s: 0x103F8930
std::vector<std::pair<std::string, std::string>> Com_GetRecommendedSettings();

} // namespace qos
