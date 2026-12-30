#include "botlib/control/ai.h"

namespace qos::bots
{
    void NoteKill(int victim, int killer, int)
    {
        if (victim < 0 || victim > clientLimit)
        {
            return;
        }
        if (killer < 0 || killer > clientLimit || killer == victim)
        {
            return;
        }
        bots[victim].lastAttacker = killer;
    }
}
