#pragma once

#include "r_d3d.h"

namespace qos
{

// Reports what the card lacks. Bit 0: shader model 2.0 is available, bit 1: shader model 3.0.
uint32_t R_CheckDxCaps(const D3DCAPS9 &caps);

} // namespace qos
