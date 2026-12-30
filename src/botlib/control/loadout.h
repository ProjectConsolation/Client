#pragma once

namespace qos::bots
{
    struct Loadout;

    const char* BuildClassResponse(int clientNum);

    bool TryWriteLoadout(int clientNum, const Loadout& loadout);
}
