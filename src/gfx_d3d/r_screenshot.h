#pragma once

#include <string>

namespace qos
{

// Saves the frame buffer as .bmp, .tga or .jpg. Call it when the frame is drawn and not swapped.
void R_SaveScreenshot(const char *path);

void R_AddScreenshotCommands(); // screenshot, screenshotJpeg, TakeScreenshot
// The path of the picture that the frame is wanted for, or "".
std::string R_TakeScreenshotRequest();

} // namespace qos
