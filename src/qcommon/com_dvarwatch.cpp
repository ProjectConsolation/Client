#include "com_dvarwatch.h"

#include <vector>

namespace qos::base
{

struct WatchedDvar
{
    dvar_s *dvar;
    std::function<void(const DvarValue &)> write;
};
static std::vector<WatchedDvar> s_watched;

void Dvar_Watch(const DvarDef &def, std::function<void(const DvarValue &)> write)
{
    s_watched.push_back({ Dvar_Register(def), std::move(write) });
    DvarValue value;
    Dvar_Read(s_watched.back().dvar, &value);
    s_watched.back().write(value);
}

void Dvar_UpdateWatched()
{
    for (const WatchedDvar &watched : s_watched)
    {
        DvarValue value;
        Dvar_Read(watched.dvar, &value);
        watched.write(value);
    }
}

} // namespace qos::base
