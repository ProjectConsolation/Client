#include <gamepad/aim/types.h>

namespace qos::gamepad::aim
{
ostream &operator<<(ostream &os, degrees d)
{
    return os << d.value << "deg";
}

ostream &operator<<(ostream &os, deg_per_s r)
{
    return os << r.value << "deg/s";
}
} // namespace qos::gamepad::aim
