#pragma once

#include "com_base.h"

#include <functional>

// Dvars of systems that keep the value in a variable of their own.
namespace qos::base
{

// Registers the dvar. write gets its value now and with each Dvar_UpdateWatched.
void Dvar_Watch(const DvarDef &def, std::function<void(const DvarValue &)> write);
void Dvar_UpdateWatched(); // once a frame

} // namespace qos::base
