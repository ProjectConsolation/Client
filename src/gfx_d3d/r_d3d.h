#pragma once

// Windows and Direct3D 9 for the renderer. Every header here that names one of their types includes this.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <d3d9.h>

#include <cstddef>
#include <cstdint>

// When windows.h came in earlier without NOMINMAX, its macros break std::min and std::max.
#undef min
#undef max
