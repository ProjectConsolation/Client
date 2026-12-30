#include "botlib/control/ai.h"
#include <cmath>
#include <cstring>

namespace qos::bots
{
    struct HipFire
    {
        static constexpr float noAdsDistance      = 200.0f;
        static constexpr float bodyHalfWidth      = 20.0f;
        static constexpr float rangeCapRifle      = 150.0f;
        static constexpr float rangeCapSmg        = 400.0f;
        static constexpr float machinePistolRange = 700.0f;
    };

    struct GunReach
    {
        static constexpr float fullDamageRange    = 2000.0f;
        static constexpr float distMultiMin       = 0.5f;
        static constexpr float shortGunReachMulti = 1.5f;
    };

    struct Shotgun
    {
        static constexpr float bodyArea      = 1800.0f;
        static constexpr float shotDamageMin = 50.0f;
        static constexpr float reachStep     = 25.0f;
        static constexpr float reachMax      = 1500.0f;
        static constexpr float maxDistance   = 500.0f;
    };

    static int ClipRounds(const playerState_t* playerState, const WeaponDef* weaponDef)
    {
        const int pool = weaponDef->iClipIndex;
        if (pool <= 0 || pool >= MAX_WEAPONS)
        {
            return 0;
        }
        return playerState->ammoclip[pool];
    }


    static int StockRounds(const playerState_t* playerState, const WeaponDef* weaponDef)
    {
        const int pool = weaponDef->iAmmoIndex;
        if (pool <= 0 || pool >= MAX_WEAPONS)
        {
            return 0;
        }
        return playerState->ammo[pool];
    }


    bool IsDryGun(const playerState_t* playerState, int weaponIndex)
    {
        const WeaponDef* weaponDef = WeaponDefOf(weaponIndex);
        if (!weaponDef)
        {
            return false;
        }
        const int weapClass = WeaponClassOf(weaponDef);
        if (weapClass < weapClassRifle || weapClass > weapClassPistol)
        {
            return false;
        }
        return ClipRounds(playerState, weaponDef) == 0 && StockRounds(playerState, weaponDef) == 0;
    }


    WeaponInfo ReadWeapon(const playerState_t* playerState)
    {
        WeaponInfo info = {};
        info.distMulti = 1.0f;
        info.index = playerState->weapon;
        if (info.index <= 0)
        {
            return info;
        }

        const WeaponDef* weaponDef = WeaponDefOf(info.index);
        if (!weaponDef)
        {
            info.index = 0;
            return info;
        }

        info.weapClass = WeaponClassOf(weaponDef);
        info.clipRounds = ClipRounds(playerState, weaponDef);
        info.hasAmmo = info.clipRounds > 0;

        const char* name = WeaponNameOf(info.index);
        if (name)
        {
            info.isSilenced = HasSubstring(name, "silencer");
            info.hasStats = TryGetGunStats(name, &info.stats);
            if (info.hasStats)
            {
                info.isFullAuto = info.stats.fireType == FireFullAuto;
                info.isBurst = info.stats.fireType == FireBurst;
            }
            else
            {
                info.isFullAuto = weaponDef->fireType == WEAPON_FIRETYPE_FULLAUTO;
            }
        }

        info.hipRange = HipFire::noAdsDistance;
        switch (info.weapClass)
        {
        case weapClassRifle:
            info.distMulti = 0.9f;
            info.hipRange = 350.0f;
            break;
        case weapClassMg:
            info.hipRange = 350.0f;
            break;
        case weapClassSmg:
            info.distMulti = 0.7f;
            info.hipRange = 500.0f;
            break;
        case weapClassPistol:
            info.distMulti = 0.5f;
            info.hipRange = 250.0f;
            break;
        case weapClassSniper:
            info.hipRange = 0.0f;
            break;
        default:
            break;
        }

        if (info.hasStats && info.weapClass != weapClassSniper && info.stats.hip.standMin > 0.0f)
        {
            info.hipRange = HipFire::bodyHalfWidth / std::tan(info.stats.hip.standMin / radToDeg);
        }

        if (info.hasStats && info.stats.minDamageRange > 0.0f)
        {
            float share = std::sqrt(info.stats.minDamageRange / GunReach::fullDamageRange);
            if (share < GunReach::distMultiMin)
            {
                share = GunReach::distMultiMin;
            }
            if (share > 1.0f)
            {
                share = 1.0f;
            }
            info.distMulti = share;
        }

        return info;
    }


    static float ShotgunReach(const GunStats& stats)
    {
        const float coneTan = std::tan(stats.hip.standMin / radToDeg);
        for (float distance = Shotgun::reachStep; distance < Shotgun::reachMax; distance += Shotgun::reachStep)
        {
            float pelletDamage = static_cast<float>(stats.damage);
            if (distance >= stats.minDamageRange)
            {
                pelletDamage = static_cast<float>(stats.minDamage);
            }
            else if (distance > stats.maxDamageRange && stats.minDamageRange > stats.maxDamageRange)
            {
                const float share = (distance - stats.maxDamageRange) / (stats.minDamageRange - stats.maxDamageRange);
                pelletDamage += (static_cast<float>(stats.minDamage) - pelletDamage) * share;
            }
            const float coneRadius = distance * coneTan;
            float hitShare = 1.0f;
            if (coneRadius > 0.0f)
            {
                hitShare = Shotgun::bodyArea / (3.14159265f * coneRadius * coneRadius);
            }
            if (hitShare > 1.0f)
            {
                hitShare = 1.0f;
            }
            if (static_cast<float>(stats.pellets) * hitShare * pelletDamage < Shotgun::shotDamageMin)
            {
                return distance - Shotgun::reachStep;
            }
        }
        return Shotgun::reachMax;
    }


    bool IsInRange(const WeaponInfo& weapon, float distanceSq)
    {
        const bool isShortGun = weapon.weapClass == weapClassPistol || weapon.weapClass == weapClassSmg;
        if (isShortGun && weapon.hasStats && weapon.stats.minDamageRange > 0.0f)
        {
            const float reach = weapon.stats.minDamageRange * GunReach::shortGunReachMulti;
            return distanceSq <= reach * reach;
        }
        if (weapon.weapClass != weapClassSpread)
        {
            return true;
        }
        if (weapon.hasStats && weapon.stats.pellets > 1)
        {
            const float reach = ShotgunReach(weapon.stats);
            return distanceSq <= reach * reach;
        }
        return distanceSq <= (Shotgun::maxDistance * Shotgun::maxDistance);
    }


    bool IsMachinePistolName(const char* name)
    {
        return IsMachinePistol(name);
    }


    bool CanAds(const WeaponInfo& weapon, float distanceSq, float hipScale)
    {
        if (weapon.weapClass == weapClassSpread || weapon.weapClass == weapClassGrenade)
        {
            return false;
        }
        if (tuning.adsClass != 0 && IsMachinePistolName(WeaponNameOf(weapon.index)))
        {
            return distanceSq > HipFire::machinePistolRange * HipFire::machinePistolRange;
        }
        float hipRange = weapon.hipRange * hipScale;
        float hipCap = HipFire::rangeCapRifle;
        if (weapon.weapClass == weapClassSmg)
        {
            hipCap = HipFire::rangeCapSmg;
        }
        if (hipRange > hipCap)
        {
            hipRange = hipCap;
        }
        return distanceSq > hipRange * hipRange;
    }


    static bool IsPistol(int index)
    {
        const WeaponDef* weaponDef = WeaponDefOf(index);
        return weaponDef && WeaponClassOf(weaponDef) == weapClassPistol;
    }


    unsigned short FindSidearm(const playerState_t* playerState)
    {
        return static_cast<unsigned short>(FindHeldWeapon(playerState, IsPistol));
    }


    static bool IsShotgun(int index)
    {
        const WeaponDef* weaponDef = WeaponDefOf(index);
        return weaponDef && WeaponClassOf(weaponDef) == weapClassSpread;
    }


    unsigned short FindShotgun(const playerState_t* playerState)
    {
        return static_cast<unsigned short>(FindHeldWeapon(playerState, IsShotgun));
    }


    int ClipRoundsOf(const playerState_t* playerState, int weaponIndex)
    {
        const WeaponDef* weaponDef = WeaponDefOf(weaponIndex);
        if (!weaponDef)
        {
            return 0;
        }
        return ClipRounds(playerState, weaponDef);
    }


    int StockRoundsOf(const playerState_t* playerState, int weaponIndex)
    {
        const WeaponDef* weaponDef = WeaponDefOf(weaponIndex);
        if (!weaponDef)
        {
            return 0;
        }
        return StockRounds(playerState, weaponDef);
    }


    static bool IsLobbedLethal(int index)
    {
        const char* name = WeaponNameOf(index);
        return name && HasSubstring(name, "frag_grenade");
    }


    int FindLethalOffhand(const playerState_t* playerState)
    {
        return FindHeldWeapon(playerState, IsLobbedLethal);
    }


    static bool IsTactical(int index)
    {
        const char* name = WeaponNameOf(index);
        return name && (HasSubstring(name, "concussion_grenade") || HasSubstring(name, "smoke_grenade")
            || HasSubstring(name, "flash_grenade") || HasSubstring(name, "tear_grenade"));
    }


    int FindTacticalOffhand(const playerState_t* playerState)
    {
        return FindHeldWeapon(playerState, IsTactical);
    }


    bool HasLethalOffhand(const playerState_t* playerState)
    {
        return FindLethalOffhand(playerState) != 0;
    }


    bool HasTacticalOffhand(const playerState_t* playerState)
    {
        return FindTacticalOffhand(playerState) != 0;
    }


    struct PickupSearch
    {
        static constexpr float searchUnits = 1200.0f;
        static constexpr float noticeUnits = 150.0f;
        static constexpr float riseUnits   = 150.0f;
        static constexpr float sightRise   = 8.0f;
    };

    struct AmmoSearch
    {
        static constexpr float preferUnits     = 600.0f;
        static constexpr int   defaultClipSize = 30;
    };

    bool IsLowOnAmmo(const playerState_t* playerState, bool* outIsDry)
    {
        const unsigned short primary = FirstHeldRealWeapon(playerState);
        if (!primary)
        {
            *outIsDry = true;
            return true;
        }
        const int clip = ClipRoundsOf(playerState, primary);
        const int stock = StockRoundsOf(playerState, primary);
        int clipSize = AmmoSearch::defaultClipSize;
        GunStats stats = {};
        if (TryGetGunStats(WeaponNameOf(primary), &stats) && stats.clipSize > 0)
        {
            clipSize = stats.clipSize;
        }
        *outIsDry = clip + stock == 0;
        return stock < clipSize;
    }


    static int ItemWeaponOf(const gentity_t* entity)
    {
        return entity->s.index;
    }


    static bool IsItemEntity(const gentity_t* entity)
    {
        return entity->r.linked != 0 && entity->s.eType == ET_ITEM;
    }


    static bool SharesAmmoPool(int held, int weapon)
    {
        const WeaponDef* itemDef = WeaponDefOf(weapon);
        const WeaponDef* heldDef = WeaponDefOf(held);
        if (!itemDef || !heldDef)
        {
            return false;
        }
        return itemDef->iAmmoIndex == heldDef->iAmmoIndex;
    }


    static bool IsPickupClaimed(int clientNum, int entity)
    {
        const int numClients = BotMaxClients();
        for (int k = 0; k < numClients && k <= clientLimit; ++k)
        {
            if (k != clientNum && bots[k].input.isActive && bots[k].task.kind == TaskPickup && bots[k].task.entity == entity)
            {
                return true;
            }
        }
        return false;
    }


    bool TryFindWeaponPickup(int clientNum, const PlayerView& self, WeaponPickup* out)
    {
        const playerState_t* playerState = PlayerStateOf(clientNum);
        const unsigned short primary = FirstHeldRealWeapon(playerState);
        const BotState& bot = bots[clientNum];
        const int now = ServerTimeMs();
        float feet[3];
        FeetOf(self, feet);
        const gentity_t* entities = g_entities;
        int best = -1;
        float bestScore = 0.0f;
        bool isBestSwap = false;
        for (int number = 0; number < MAX_GENTITIES; ++number)
        {
            const gentity_t* entity = &entities[number];
            if (!IsItemEntity(entity))
            {
                continue;
            }
            const float* origin = entity->r.currentOrigin;
            const float distanceSq = DistanceSq2D(feet, origin);
            if (distanceSq > PickupSearch::searchUnits * PickupSearch::searchUnits || std::fabs(origin[2] - feet[2]) > PickupSearch::riseUnits)
            {
                continue;
            }
            const int weapon = ItemWeaponOf(entity);
            const WeaponDef* weaponDef = WeaponDefOf(weapon);
            if (!weaponDef)
            {
                continue;
            }
            GunStats stats = {};
            const bool isGun = TryGetGunStats(WeaponNameOf(weapon), &stats);
            if (!isGun)
            {
                continue;
            }
            const bool isAvoidedItem = number == bot.pickupAvoidEntity && now < bot.pickupAvoidUntil;
            const bool isAvoidedWeapon = weapon == bot.pickupAvoidWeapon && now < bot.pickupAvoidWeaponUntil;
            if (isAvoidedItem || isAvoidedWeapon || IsPickupClaimed(clientNum, number))
            {
                continue;
            }
            const float itemPoint[3] = { origin[0], origin[1], origin[2] + PickupSearch::sightRise };
            if (distanceSq > PickupSearch::noticeUnits * PickupSearch::noticeUnits && !SightLine(self.eye, itemPoint, clientNum))
            {
                continue;
            }
            const bool isAmmo = primary && SharesAmmoPool(primary, weapon);
            if (!isAmmo && std::strcmp(weaponDef->szInternalName, "p99_ammo") == 0)
            {
                continue;
            }
            const bool isHeld = FindHeldWeapon(playerState, [weapon](int held)
            {
                return held == weapon;
            }) != 0;
            if (!isAmmo && isHeld)
            {
                continue;
            }
            float score = std::sqrt(distanceSq);
            if (isAmmo)
            {
                score -= AmmoSearch::preferUnits;
            }
            if (best < 0 || score < bestScore)
            {
                best = number;
                bestScore = score;
                isBestSwap = !isAmmo;
            }
        }
        if (best < 0)
        {
            return false;
        }
        const float* origin = entities[best].r.currentOrigin;
        out->entity = best;
        out->origin[0] = origin[0];
        out->origin[1] = origin[1];
        out->origin[2] = origin[2];
        out->isSwap = isBestSwap;
        return true;
    }


    bool IsWeaponPickupThere(int entity, float* outOrigin)
    {
        if (entity < 0 || entity >= MAX_GENTITIES)
        {
            return false;
        }
        const gentity_t* item = &g_entities[entity];
        if (!IsItemEntity(item))
        {
            return false;
        }
        const float* origin = item->r.currentOrigin;
        outOrigin[0] = origin[0];
        outOrigin[1] = origin[1];
        outOrigin[2] = origin[2];
        return true;
    }
}
