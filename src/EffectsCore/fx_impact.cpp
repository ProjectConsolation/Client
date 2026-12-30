// The impact table: which effect a hit plays, by what hit and what was hit.
// (CG_ImpactEffectForWeapon. The hit sounds that it also picks belong to the client's media.)

#include "fx_system.h"

namespace qos
{

// jb_mp_s: 0x10294C70. The names are those of CoD4, in whose order the types are.
int32_t FX_GetImpactTypeForWeapon(int32_t weaponImpactType, uint32_t impactFlags)
{
    const int32_t exit = (impactFlags & FX_IMPACT_FLAG_EXIT) ? 1 : 0;
    switch (weaponImpactType)
    {
    case 1: // small bullet
        return 0 + exit;
    case 2: // large bullet
        return 2 + exit;
    case 3:
        return 6 + exit;
    case 4:
        return 4 + exit;
    case 5: // grenade bounce
        return 8;
    case 6: // grenade explosion
        return 9;
    case 7: // rocket explosion
        return 10;
    case 8: // projectile that does not explode
        return 11;
    default:
        return -1;
    }
}

// jb_mp_s: 0x10294C70
const FxEffectDef *FX_GetImpactEffect(const FxImpactTable *table, int32_t weaponImpactType, int32_t surfType,
    uint32_t impactFlags)
{
    const int32_t impactType = FX_GetImpactTypeForWeapon(weaponImpactType, impactFlags);
    if (impactType < 0 || !table || !table->table || surfType < 0 || surfType >= FX_IMPACT_NONFLESH_COUNT)
        return nullptr;
    const FxImpactEntry &entry = table->table[impactType];
    if (surfType != FX_IMPACT_SURF_TYPE_FLESH)
        return entry.nonflesh[surfType];
    const int32_t flesh =
        ((impactFlags & FX_IMPACT_FLAG_FATAL) ? 1 : 0) + ((impactFlags & FX_IMPACT_FLAG_HEAD) ? 2 : 0);
    return entry.flesh[flesh];
}

} // namespace qos
