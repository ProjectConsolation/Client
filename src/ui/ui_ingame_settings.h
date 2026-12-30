#pragma once

namespace qos
{

// The Client mod's additions to the pause menu: more gameplay options, a page for the controller and one for the
// graphics. They are made of the stock menus' own items.
void UI_AddIngameSettingsCommands();
void UI_UpdateIngameSettings(); // before the menus are drawn

} // namespace qos
