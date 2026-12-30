#pragma once

namespace qos::bots
{
    struct NamePick
    {
        const char* name;
        int weight;
    };

    struct WeaponPick
    {
        const char* name;
        int weight;
        NamePick attachments[4];
    };

    struct LoadoutPool
    {
        const WeaponPick* primaries;
        int primaryCount;
        const WeaponPick* sidearms;
        int sidearmCount;
        const NamePick* grenades;
        int grenadeCount;
        const NamePick* gadgets1;
        int gadget1Count;
        const NamePick* gadgets2;
        int gadget2Count;
    };

    extern const LoadoutPool rusherPool;
    extern const LoadoutPool slayerPool;
    extern const LoadoutPool anchorPool;
    extern const LoadoutPool flankerPool;
    extern const LoadoutPool sniperPool;
    extern const LoadoutPool supportPool;
    extern const LoadoutPool sniperLobbyPool;
    extern const LoadoutPool grenadierPool;
    extern const LoadoutPool brawlerPool;
    extern const LoadoutPool shotgunnerPool;
    extern const LoadoutPool camperPool;
    extern const LoadoutPool noobPool;
    extern const LoadoutPool tryhardPool;
}
