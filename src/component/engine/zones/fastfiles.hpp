#pragma once

namespace fastfiles
{
	// True when <zone_name>.ff is in one of the game's or client's zone folders.
	bool is_zone_installed(const std::string& zone_name);
	void enum_assets(const game::XAssetType type, const std::function<void(game::XAssetHeader)>& callback, const bool include_override);
}
