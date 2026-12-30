#include "botlib/control/weapondata.h"
#include "botlib/bot_game.h"

namespace qos::bots
{
    const GunClass gunClasses[] = {
        { "aksu", weapClassRifle },
        { "aug", weapClassRifle },
        { "m14", weapClassRifle },
        { "m4", weapClassRifle },
        { "m60e3", weapClassMg },
        { "scar", weapClassRifle },
        { "svd_dragunov", weapClassSniper },
        { "vkp08", weapClassRifle },
        { "wa2000", weapClassSniper },
    };
    const int gunClassCount = sizeof(gunClasses) / sizeof(gunClasses[0]);
}
