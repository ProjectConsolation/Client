#pragma once

#include <cstdint>
#include <stdexcept>

namespace qos
{

// An error that ends the match, but not the program: ERR_DROP and the two kinds of disconnecting.
struct MatchEndedError : std::runtime_error
{
    using std::runtime_error::runtime_error;
    bool isNotice = false; // nothing went wrong
};

// The server, the client and the network between them.
void Net_Connect();             // the tables; the game and the client game bring their own
void Net_Start();               // after them, the menus and the sound
void Net_Stop();
// Once a frame, before the picture. Input is read again between them.
void Net_ServerFrame(int32_t msec);
void Net_ClientFrame(int32_t msec);
void Net_DedicatedFrame();

} // namespace qos
