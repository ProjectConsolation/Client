#pragma once

#include <cmath>
#include <cstdint>

// To the nearest whole number, halves mostly up: the DLL adds a tiny bit and stores with fistp. Its decompiled form
// looks like a cast, (int)(x + 9.313225746154785e-10), but it does not cut.
inline int32_t SnapFloatToInt(float value)
{
    return (int32_t)std::lrint((double)value + 9.313225746154785e-10);
}

// The next whole number that is not lower, made in the same way: (int)(x + 0.4999999990686774) in the decompiler.
inline int32_t SnapFloatToIntUp(float value)
{
    return (int32_t)std::lrint((double)value + 0.4999999990686774);
}
