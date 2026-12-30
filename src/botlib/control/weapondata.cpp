#include "botlib/control/weapondata.h"
#include "botlib/bot_game.h"
#include <cstring>

namespace qos::bots
{
    int WeaponClassOf(const WeaponDef* weaponDef)
    {
        if (!weaponDef)
        {
            return weapClassOther;
        }
        const char* name = weaponDef->szInternalName;
        if (name && weaponDef->weapType == WEAPTYPE_BULLET)
        {
            if (std::strncmp(name, "gold_", 5) == 0)
            {
                name += 5;
            }
            for (int i = 0; i < gunClassCount; ++i)
            {
                const size_t length = std::strlen(gunClasses[i].gun);
                if (std::strncmp(name, gunClasses[i].gun, length) == 0 && name[length] == '_')
                {
                    return gunClasses[i].weapClass;
                }
            }
        }
        switch (weaponDef->weapClass)
        {
        case WEAPCLASS_RIFLE:
            return weapClassRifle;
        case WEAPCLASS_MG:
            return weapClassMg;
        case WEAPCLASS_SMG:
            return weapClassSmg;
        case WEAPCLASS_SPREAD:
            return weapClassSpread;
        case WEAPCLASS_PISTOL:
            return weapClassPistol;
        case WEAPCLASS_GRENADE:
            return weapClassGrenade;
        default:
            return weapClassOther;
        }
    }
}

namespace qos::bots
{
    static constexpr int hitLocationHead = 2;


    static const WeaponDef* FindWeaponDef(const char* name)
    {
        if (!name)
        {
            return nullptr;
        }
        const int last = BG_GetNumWeapons() - 1;
        for (int index = 1; index <= last; ++index)
        {
            const WeaponDef* weaponDef = BotWeaponDef(index);
            if (weaponDef && weaponDef->szInternalName == name)
            {
                return weaponDef;
            }
        }
        for (int index = 1; index <= last; ++index)
        {
            const WeaponDef* weaponDef = BotWeaponDef(index);
            if (weaponDef && weaponDef->szInternalName && std::strcmp(weaponDef->szInternalName, name) == 0)
            {
                return weaponDef;
            }
        }
        return nullptr;
    }


    static bool IsBulletGun(const WeaponDef* weaponDef)
    {
        if (!weaponDef || weaponDef->weapType != WEAPTYPE_BULLET)
        {
            return false;
        }
        return weaponDef->weapClass >= WEAPCLASS_RIFLE && weaponDef->weapClass <= WEAPCLASS_PISTOL;
    }


    bool TryGetGunStats(const char* weaponName, GunStats* out)
    {
        const WeaponDef* def = FindWeaponDef(weaponName);
        if (!IsBulletGun(def))
        {
            return false;
        }

        *out = {};
        out->gun = def->szInternalName;
        switch (def->fireType)
        {
        case WEAPON_FIRETYPE_FULLAUTO:
            out->fireType = FireFullAuto;
            break;
        case WEAPON_FIRETYPE_BURSTFIRE2:
        case WEAPON_FIRETYPE_BURSTFIRE3:
        case WEAPON_FIRETYPE_BURSTFIRE4:
            out->fireType = FireBurst;
            out->burstRounds = def->fireType;
            break;
        default:
            out->fireType = FireSingle;
            break;
        }
        out->clipSize = def->iClipSize;
        out->fireTimeMs = def->iFireTime;
        out->rechamberTimeMs = def->iRechamberTime;
        out->reloadTimeMs = def->iReloadTime;
        out->reloadEmptyTimeMs = def->iReloadEmptyTime;
        out->reloadAddTimeMs = def->iReloadAddTime;
        out->dropTimeMs = def->iDropTime;
        out->raiseTimeMs = def->iRaiseTime;
        out->quickDropTimeMs = def->quickDropTime;
        out->quickRaiseTimeMs = def->quickRaiseTime;
        out->adsInTimeMs = def->iAdsTransInTime;
        out->adsOutTimeMs = def->iAdsTransOutTime;
        out->adsSpread = def->fAdsSpread;
        out->damage = def->damage;
        out->minDamage = def->minDamage;
        out->maxDamageRange = def->fMaxDamageRange;
        out->minDamageRange = def->fMinDamageRange;
        out->headMulti = def->locationDamageMultipliers[hitLocationHead];
        out->pellets = def->weapClass == WEAPCLASS_SPREAD ? def->shotCount : 1;

        out->hip.standMin = def->fHipSpreadStandMin;
        out->hip.duckedMin = def->fHipSpreadDuckedMin;
        out->hip.proneMin = def->fHipSpreadDuckedMin;
        out->hip.standMax = def->hipSpreadStandMax;
        out->hip.duckedMax = def->hipSpreadDuckedMax;
        out->hip.proneMax = def->hipSpreadDuckedMax;
        out->hip.decayRate = def->fHipSpreadDecayRate;
        out->hip.fireAdd = def->fHipSpreadFireAdd;
        out->hip.turnAdd = def->fHipSpreadTurnAdd;
        out->hip.moveAdd = def->fHipSpreadMoveAdd;
        out->hip.duckedDecay = def->fHipSpreadDuckedDecay;
        out->hip.proneDecay = 1.0f;

        out->adsKick = { def->fAdsViewKickPitchMin, def->fAdsViewKickPitchMax, def->fAdsViewKickYawMin,
                         def->fAdsViewKickYawMax, def->fAdsViewKickCenterSpeed };
        out->hipKick = { def->fHipViewKickPitchMin, def->fHipViewKickPitchMax, def->fHipViewKickYawMin,
                         def->fHipViewKickYawMax, def->fHipViewKickCenterSpeed };
        return true;
    }


    bool TryGetViewKick(const char* weaponName, bool isAds, ViewKick* out)
    {
        GunStats stats = {};
        if (!TryGetGunStats(weaponName, &stats))
        {
            return false;
        }
        if (isAds)
        {
            *out = stats.adsKick;
        }
        else
        {
            *out = stats.hipKick;
        }
        return true;
    }


    bool IsMachinePistol(const char* weaponName)
    {
        const WeaponDef* weaponDef = FindWeaponDef(weaponName);
        return IsBulletGun(weaponDef) && weaponDef->inventoryType == WEAPINVENTORY_SIDEARM
            && weaponDef->fireType == WEAPON_FIRETYPE_FULLAUTO;
    }
}
