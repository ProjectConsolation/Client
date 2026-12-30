#pragma once

// The full-screen videos of the start and of the command cinematic, and the logo of the command bik.

namespace qos
{

void CL_InitCinematics(); // the commands
void CL_PlayIntro();      // the legal notice; with the command line switch +unattended none
void CL_DrawLogo();       // while the state is CA_LOGO
void CL_UpdateCinematic(); // each frame: ends the video and opens the menu behind it

} // namespace qos
