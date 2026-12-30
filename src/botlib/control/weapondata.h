#pragma once

namespace qos::bots
{
    enum FireType
    {
        FireFullAuto     = 0,
        FireSingle       = 1,
        FireBurst        = 2,
        FireDoubleBarrel = 3,
    };

    struct ViewKick
    {
        float pitchMin;
        float pitchMax;
        float yawMin;
        float yawMax;
        float centerSpeed;
    };

    struct HipSpread
    {
        float standMin;
        float duckedMin;
        float proneMin;
        float standMax;
        float duckedMax;
        float proneMax;
        float decayRate;
        float fireAdd;
        float turnAdd;
        float moveAdd;
        float duckedDecay;
        float proneDecay;
    };

    struct GunStats
    {
        const char* gun;
        FireType fireType;
        int burstRounds;
        int clipSize;
        int fireTimeMs;
        int rechamberTimeMs;
        int reloadTimeMs;
        int reloadEmptyTimeMs;
        int reloadAddTimeMs;
        int dropTimeMs;
        int raiseTimeMs;
        int quickDropTimeMs;
        int quickRaiseTimeMs;
        int adsInTimeMs;
        int adsOutTimeMs;
        float adsSpread;
        int damage;
        int minDamage;
        float maxDamageRange;
        float minDamageRange;
        float headMulti;
        int pellets;
        HipSpread hip;
        ViewKick adsKick;
        ViewKick hipKick;
    };

    struct GunClass
    {
        const char* gun;
        int weapClass;
    };
    extern const GunClass gunClasses[];
    extern const int gunClassCount;

    bool TryGetGunStats(const char* weaponName, GunStats* out);

    bool TryGetViewKick(const char* weaponName, bool isAds, ViewKick* out);

    bool IsMachinePistol(const char* weaponName);
}
