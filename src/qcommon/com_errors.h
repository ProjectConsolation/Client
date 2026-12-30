#pragma once

#include <stdexcept>

namespace qos
{

// An error that ends the program (ERR_FATAL). Every other one ends the match, once there is a menu to go back to.
struct FatalError : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

} // namespace qos
