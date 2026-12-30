#pragma once

namespace qos::bots
{
    struct Identity
    {
        const char* name;
    };

    void LoadIdentities();

    Identity RollIdentity(const char* const* takenNames, int takenCount);
}
