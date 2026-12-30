#include "botlib/control/loadouttable.h"

namespace qos::bots
{
    template <typename T, int N>
    static constexpr int CountOf(const T (&)[N])
    {
        return N;
    }

    static const WeaponPick rusherPrimaries[] = {
        { "saf45_mp", 35, { { "silencer", 60 }, { nullptr, 40 } } },
        { "calico_mp", 30, { { "silencer", 35 }, { nullptr, 40 }, { "silencer_red_dot", 25 } } },
        { "mp5_mp", 35, { { "silencer", 60 }, { nullptr, 40 } } },
    };
    static const WeaponPick rusherSidearms[] = {
        { "glock_18_mp", 20, { { nullptr, 60 }, { "silencer", 40 } } },
        { "mac11_mp", 15, { { nullptr, 55 }, { "silencer", 45 } } },
        { "p99_mp", 20, { { nullptr, 100 } } },
        { "colt1911_mp", 15, { { nullptr, 50 }, { "silencer", 50 } } },
        { "glock_mp", 15, { { nullptr, 50 }, { "silencer", 50 } } },
        { "nailgun_mp", 5, { { nullptr, 100 } } },
    };
    static const NamePick rusherGrenades[] = { { "frag_grenade_mp", 65 }, { "proxmine_mp", 40 }, { "concussion_grenade_mp", 40 }, { "flash_grenade_mp", 30 }, { "tear_grenade_mp", 15 }, { "smoke_grenade_mp", 15 } };
    static const NamePick rusherGadgets1[] = { { "specialty_faster_reload", 40 }, { "specialty_extra_health", 25 }, { "specialty_trigger_happy", 20 }, { "specialty_extra_damage", 15 } };
    static const NamePick rusherGadgets2[] = { { "specialty_silent_footsteps", 50 }, { "specialty_off_the_cuff", 20 }, { "specialty_kung_fu", 15 }, { "specialty_flak_vest", 15 } };

    static const WeaponPick slayerPrimaries[] = {
        { "m4_mp", 18, { { "silencer_red_dot", 30 }, { "red_dot", 30 }, { nullptr, 40 } } },
        { "vkp08_mp", 16, { { "silencer", 30 }, { nullptr, 55 }, { "acog", 15 } } },
        { "scar_mp", 14, { { "silencer_red_dot", 35 }, { "red_dot", 30 }, { nullptr, 35 } } },
        { "aug_mp", 20, { { nullptr, 79 }, { "silencer", 21 } } },
        { "aksu_mp", 14, { { "red_dot", 30 }, { nullptr, 30 }, { "acog", 20 }, { "silencer", 20 } } },
        { "m14_mp", 10, { { "acog", 35 }, { "red_dot", 35 }, { "silencer", 30 } } },
    };
    static const WeaponPick slayerSidearms[] = {
        { "p99_mp", 25, { { nullptr, 100 } } },
        { "sw500_mp", 15, { { nullptr, 100 } } },
        { "glock_18_mp", 15, { { nullptr, 50 }, { "silencer", 50 } } },
        { "mac11_mp", 15, { { "silencer", 40 }, { nullptr, 60 } } },
        { "colt1911_mp", 15, { { nullptr, 50 }, { "silencer", 50 } } },
        { "glock_mp", 15, { { nullptr, 50 }, { "silencer", 50 } } },
        { "nailgun_mp", 5, { { nullptr, 100 } } },
    };
    static const NamePick slayerGrenades[] = { { "frag_grenade_mp", 75 }, { "proxmine_mp", 50 }, { "flash_grenade_mp", 35 }, { "concussion_grenade_mp", 35 }, { "smoke_grenade_mp", 20 } };
    static const NamePick slayerGadgets1[] = { { "specialty_faster_reload", 55 }, { "specialty_extra_ammo", 30 }, { "specialty_extra_damage", 15 } };
    static const NamePick slayerGadgets2[] = { { "specialty_off_the_cuff", 35 }, { "specialty_silent_footsteps", 35 }, { "specialty_flak_vest", 15 }, { "specialty_extra_health", 15 } };

    static const WeaponPick anchorPrimaries[] = {
        { "m60e3_mp", 54, { { nullptr, 131 }, { "red_dot", 49 } } },
        { "m4_mp", 14, { { nullptr, 70 }, { "red_dot", 30 } } },
        { "scar_mp", 14, { { "acog", 40 }, { "red_dot", 35 }, { nullptr, 25 } } },
        { "m14_mp", 10, { { "acog", 100 } } },
    };
    static const WeaponPick anchorSidearms[] = {
        { "p99_mp", 35, { { nullptr, 100 } } },
        { "sw500_mp", 25, { { nullptr, 100 } } },
        { "mac11_mp", 15, { { nullptr, 100 } } },
        { "colt1911_mp", 15, { { nullptr, 100 } } },
        { "glock_mp", 15, { { nullptr, 100 } } },
        { "nailgun_mp", 5, { { nullptr, 100 } } },
    };
    static const NamePick anchorGrenades[] = { { "frag_grenade_mp", 100 }, { "proxmine_mp", 70 }, { "concussion_grenade_mp", 40 }, { "flash_grenade_mp", 25 }, { "tear_grenade_mp", 15 }, { "smoke_grenade_mp", 25 } };
    static const NamePick anchorGadgets1[] = { { "specialty_extra_ammo", 55 }, { "specialty_faster_reload", 45 } };
    static const NamePick anchorGadgets2[] = { { "specialty_off_the_cuff", 40 }, { "specialty_explosive_awareness", 30 }, { "specialty_flak_vest", 15 }, { "specialty_proxy_mines", 10 }, { "specialty_stability", 5 } };

    static const WeaponPick flankerPrimaries[] = {
        { "saf45_mp", 22, { { "silencer", 100 } } },
        { "m4_mp", 18, { { "silencer", 60 }, { "silencer_red_dot", 40 } } },
        { "vkp08_mp", 14, { { "silencer", 100 } } },
        { "aug_mp", 12, { { "silencer", 100 } } },
        { "calico_mp", 14, { { "silencer", 100 } } },
        { "mp5_mp", 10, { { "silencer", 100 } } },
    };
    static const WeaponPick flankerSidearms[] = {
        { "p99_mp", 35, { { "silencer", 50 }, { nullptr, 50 } } },
        { "glock_18_mp", 20, { { "silencer", 60 }, { nullptr, 40 } } },
        { "mac11_mp", 20, { { "silencer", 70 }, { nullptr, 30 } } },
        { "sw500_mp", 10, { { nullptr, 100 } } },
        { "colt1911_mp", 15, { { "silencer", 70 }, { nullptr, 30 } } },
        { "glock_mp", 15, { { "silencer", 70 }, { nullptr, 30 } } },
    };
    static const NamePick flankerGrenades[] = { { "frag_grenade_mp", 60 }, { "proxmine_mp", 50 }, { "flash_grenade_mp", 40 }, { "concussion_grenade_mp", 30 }, { "smoke_grenade_mp", 25 } };
    static const NamePick flankerGadgets1[] = { { "specialty_faster_reload", 30 }, { "specialty_extra_damage", 25 }, { "specialty_trigger_happy", 25 }, { "specialty_extra_health", 20 } };
    static const NamePick flankerGadgets2[] = { { "specialty_silent_footsteps", 70 }, { "specialty_kung_fu", 15 }, { "specialty_gloves", 15 } };

    static const WeaponPick sniperPrimaries[] = {
        { "wa2000_mp", 80, { { nullptr, 15 }, { "silencer", 1 } } },
        { "svd_dragunov_mp", 20, { { nullptr, 80 }, { "silencer", 20 } } },
    };
    static const WeaponPick sniperSidearms[] = {
        { "p99_mp", 35, { { nullptr, 100 } } },
        { "sw500_mp", 30, { { nullptr, 100 } } },
        { "mac11_mp", 20, { { nullptr, 100 } } },
        { "glock_18_mp", 15, { { nullptr, 100 } } },
        { "colt1911_mp", 15, { { nullptr, 100 } } },
        { "glock_mp", 15, { { nullptr, 100 } } },
    };
    static const NamePick sniperGrenades[] = { { "proxmine_mp", 60 }, { "concussion_grenade_mp", 65 }, { "flash_grenade_mp", 35 }, { "smoke_grenade_mp", 25 } };
    static const NamePick sniperGadgets1[] = { { "specialty_faster_reload", 93 }, { "specialty_stability", 7 } };
    static const NamePick sniperGadgets2[] = { { "specialty_off_the_cuff", 70 }, { "specialty_proxy_mines", 15 }, { "specialty_extra_health", 15 } };

    static const WeaponPick supportPrimaries[] = {
        { "m60e3_mp", 50, { { nullptr, 268 }, { "red_dot", 177 }, { "silencer", 55 } } },
        { "m4_mp", 15, { { nullptr, 35 }, { "red_dot", 35 }, { "silencer", 30 } } },
        { "scar_mp", 13, { { nullptr, 40 }, { "acog", 30 }, { "red_dot", 30 } } },
        { "aksu_mp", 12, { { nullptr, 35 }, { "red_dot", 35 }, { "silencer", 30 } } },
    };
    static const WeaponPick supportSidearms[] = {
        { "p99_mp", 50, { { nullptr, 100 } } },
        { "sw500_mp", 15, { { nullptr, 100 } } },
        { "colt1911_mp", 12, { { nullptr, 100 } } },
        { "glock_mp", 12, { { nullptr, 100 } } },
        { "nailgun_mp", 6, { { nullptr, 100 } } },
    };
    static const NamePick supportGrenades[] = { { "frag_grenade_mp", 80 }, { "proxmine_mp", 60 }, { "concussion_grenade_mp", 35 }, { "flash_grenade_mp", 25 }, { "smoke_grenade_mp", 35 } };
    static const NamePick supportGadgets1[] = { { "specialty_extra_ammo", 60 }, { "specialty_faster_reload", 40 } };
    static const NamePick supportGadgets2[] = { { "specialty_explosive_awareness", 35 }, { "specialty_off_the_cuff", 35 }, { "specialty_explosives_expert", 10 }, { "specialty_flak_vest", 10 }, { "specialty_massive_arsenal", 10 } };

    static const WeaponPick sniperLobbyPrimaries[] = {
        { "wa2000_mp", 100, { { nullptr, 100 } } },
    };
    static const WeaponPick sniperLobbySidearms[] = {
        { "p99_mp", 40, { { nullptr, 100 } } },
        { "sw500_mp", 25, { { nullptr, 100 } } },
        { "mac11_mp", 20, { { nullptr, 100 } } },
        { "glock_18_mp", 15, { { nullptr, 100 } } },
    };
    static const NamePick sniperLobbyGrenades[] = { { "proxmine_mp", 100 }, { "concussion_grenade_mp", 75 }, { "flash_grenade_mp", 25 } };
    static const NamePick sniperLobbyGadgets1[] = { { "specialty_faster_reload", 93 }, { "specialty_stability", 7 } };
    static const NamePick sniperLobbyGadgets2[] = { { "specialty_off_the_cuff", 100 } };

    static const WeaponPick grenadierPrimaries[] = {
        { "m4_mp", 20, { { nullptr, 70 }, { "red_dot", 30 } } },
        { "vkp08_mp", 16, { { nullptr, 100 } } },
        { "aksu_mp", 16, { { nullptr, 70 }, { "red_dot", 30 } } },
        { "scar_mp", 14, { { nullptr, 100 } } },
        { "m14_mp", 12, { { nullptr, 100 } } },
        { "aug_mp", 22, { { nullptr, 100 } } },
    };
    static const WeaponPick grenadierSidearms[] = {
        { "p99_mp", 100, { { nullptr, 100 } } },
        { "colt1911_mp", 25, { { nullptr, 100 } } },
        { "glock_mp", 25, { { nullptr, 100 } } },
        { "nailgun_mp", 10, { { nullptr, 100 } } },
    };
    static const NamePick grenadierGrenades[] = { { "frag_grenade_mp", 100 }, { "proxmine_mp", 60 }, { "concussion_grenade_mp", 60 }, { "flash_grenade_mp", 40 }, { "smoke_grenade_mp", 30 } };
    static const NamePick grenadierGadgets1[] = { { "specialty_extra_special", 100 } };
    static const NamePick grenadierGadgets2[] = { { "specialty_off_the_cuff", 40 }, { "specialty_silent_footsteps", 30 }, { "specialty_explosives_expert", 30 } };

    static const WeaponPick brawlerPrimaries[] = {
        { "saf45_mp", 40, { { "silencer", 100 } } },
        { "calico_mp", 30, { { "silencer", 100 } } },
        { "s1300_pump_mp", 30, { { nullptr, 100 } } },
    };
    static const WeaponPick brawlerSidearms[] = {
        { "p99_mp", 60, { { nullptr, 100 } } },
        { "sw500_mp", 40, { { nullptr, 100 } } },
        { "colt1911_mp", 15, { { nullptr, 100 } } },
        { "glock_mp", 15, { { nullptr, 100 } } },
        { "nailgun_mp", 20, { { nullptr, 100 } } },
    };
    static const NamePick brawlerGrenades[] = { { "frag_grenade_mp", 30 }, { "proxmine_mp", 50 }, { "concussion_grenade_mp", 70 }, { "flash_grenade_mp", 30 }, { "smoke_grenade_mp", 40 } };
    static const NamePick brawlerGadgets1[] = { { "specialty_kung_fu", 40 }, { "specialty_extra_health", 30 }, { "specialty_flak_vest", 30 } };
    static const NamePick brawlerGadgets2[] = { { "specialty_silent_footsteps", 100 } };

    static const WeaponPick shotgunnerPrimaries[] = {
        { "s1300_pump_mp", 40, { { nullptr, 85 }, { "red_dot", 15 } } },
        { "s1300_auto_mp", 60, { { nullptr, 100 } } },
    };
    static const WeaponPick shotgunnerSidearms[] = {
        { "glock_18_mp", 20, { { nullptr, 60 }, { "silencer", 40 } } },
        { "mac11_mp", 15, { { nullptr, 55 }, { "silencer", 45 } } },
        { "p99_mp", 20, { { nullptr, 100 } } },
        { "colt1911_mp", 12, { { nullptr, 100 } } },
        { "glock_mp", 12, { { nullptr, 100 } } },
        { "nailgun_mp", 6, { { nullptr, 100 } } },
    };
    static const NamePick shotgunnerGrenades[] = { { "frag_grenade_mp", 70 }, { "proxmine_mp", 50 }, { "concussion_grenade_mp", 60 }, { "flash_grenade_mp", 40 }, { "smoke_grenade_mp", 30 } };
    static const NamePick shotgunnerGadgets1[] = { { "specialty_faster_reload", 40 }, { "specialty_extra_health", 30 }, { "specialty_extra_damage", 30 } };
    static const NamePick shotgunnerGadgets2[] = { { "specialty_silent_footsteps", 40 }, { "specialty_off_the_cuff", 30 }, { "specialty_flak_vest", 20 }, { "specialty_kung_fu", 10 } };

    static const WeaponPick camperPrimaries[] = {
        { "m60e3_mp", 54, { { nullptr, 83 }, { "red_dot", 7 } } },
        { "scar_mp", 16, { { "acog", 40 }, { "scope", 35 }, { "silencer", 25 } } },
        { "m4_mp", 14, { { "silencer", 40 }, { "scope", 35 }, { nullptr, 25 } } },
        { "saf45_mp", 16, { { "silencer", 70 }, { nullptr, 30 } } },
    };
    static const WeaponPick camperSidearms[] = {
        { "p99_mp", 50, { { nullptr, 100 } } },
        { "sw500_mp", 20, { { nullptr, 100 } } },
        { "colt1911_mp", 12, { { nullptr, 50 }, { "silencer", 50 } } },
        { "glock_mp", 12, { { nullptr, 50 }, { "silencer", 50 } } },
        { "nailgun_mp", 6, { { nullptr, 100 } } },
    };
    static const NamePick camperGrenades[] = { { "frag_grenade_mp", 100 }, { "proxmine_mp", 65 }, { "concussion_grenade_mp", 40 }, { "flash_grenade_mp", 30 }, { "smoke_grenade_mp", 20 } };
    static const NamePick camperGadgets1[] = { { "specialty_extra_ammo", 50 }, { "specialty_faster_reload", 50 } };
    static const NamePick camperGadgets2[] = { { "specialty_explosive_awareness", 40 }, { "specialty_off_the_cuff", 30 }, { "specialty_proxy_mines", 15 }, { "specialty_self_preservation", 5 }, { "specialty_stability", 5 }, { "specialty_blind_fold", 5 } };

    static const WeaponPick noobPrimaries[] = {
        { "m4_mp", 20, { { nullptr, 100 } } },
        { "scar_mp", 16, { { nullptr, 100 } } },
        { "aksu_mp", 14, { { nullptr, 60 }, { "acog", 40 } } },
        { "mp5_mp", 14, { { nullptr, 100 } } },
        { "aug_mp", 12, { { nullptr, 100 } } },
        { "calico_mp", 12, { { nullptr, 100 } } },
        { "wa2000_mp", 12, { { nullptr, 100 } } },
    };
    static const WeaponPick noobSidearms[] = {
        { "p99_mp", 55, { { nullptr, 100 } } },
        { "glock_18_mp", 25, { { nullptr, 100 } } },
        { "sw500_mp", 20, { { nullptr, 100 } } },
        { "colt1911_mp", 15, { { nullptr, 100 } } },
        { "glock_mp", 20, { { nullptr, 100 } } },
        { "nailgun_mp", 15, { { nullptr, 100 } } },
    };
    static const NamePick noobGrenades[] = { { "frag_grenade_mp", 85 }, { "proxmine_mp", 70 }, { "flash_grenade_mp", 50 }, { "concussion_grenade_mp", 50 }, { "smoke_grenade_mp", 30 } };
    static const NamePick noobGadgets1[] = { { "specialty_faster_reload", 40 }, { "specialty_extra_ammo", 30 }, { "specialty_extra_health", 15 }, { "specialty_massive_arsenal", 15 } };
    static const NamePick noobGadgets2[] = { { "specialty_off_the_cuff", 40 }, { "specialty_silent_footsteps", 30 }, { "specialty_self_preservation", 10 }, { "specialty_blind_fold", 10 }, { "specialty_gloves", 10 } };

    static const WeaponPick tryhardPrimaries[] = {
        { "saf45_mp", 26, { { "silencer", 70 }, { nullptr, 30 } } },
        { "calico_mp", 18, { { nullptr, 65 }, { "silencer", 35 } } },
        { "mp5_mp", 16, { { nullptr, 40 }, { "silencer", 60 } } },
        { "m4_mp", 14, { { "silencer", 40 }, { "silencer_red_dot", 30 }, { nullptr, 30 } } },
        { "vkp08_mp", 14, { { nullptr, 70 }, { "silencer", 30 } } },
        { "aksu_mp", 12, { { "red_dot", 40 }, { "silencer", 30 }, { nullptr, 30 } } },
    };
    static const WeaponPick tryhardSidearms[] = {
        { "glock_18_mp", 25, { { nullptr, 50 }, { "silencer", 50 } } },
        { "p99_mp", 30, { { nullptr, 100 } } },
        { "colt1911_mp", 15, { { nullptr, 50 }, { "silencer", 50 } } },
        { "glock_mp", 15, { { nullptr, 50 }, { "silencer", 50 } } },
    };
    static const NamePick tryhardGrenades[] = { { "frag_grenade_mp", 65 }, { "proxmine_mp", 40 }, { "flash_grenade_mp", 55 }, { "concussion_grenade_mp", 45 }, { "smoke_grenade_mp", 15 } };
    static const NamePick tryhardGadgets1[] = { { "specialty_faster_reload", 40 }, { "specialty_trigger_happy", 30 }, { "specialty_extra_damage", 30 } };
    static const NamePick tryhardGadgets2[] = { { "specialty_silent_footsteps", 60 }, { "specialty_extra_health", 20 }, { "specialty_flak_vest", 20 } };

    const LoadoutPool rusherPool = {
        rusherPrimaries, CountOf(rusherPrimaries), rusherSidearms, CountOf(rusherSidearms),
        rusherGrenades, CountOf(rusherGrenades), rusherGadgets1, CountOf(rusherGadgets1), rusherGadgets2, CountOf(rusherGadgets2),
    };
    const LoadoutPool slayerPool = {
        slayerPrimaries, CountOf(slayerPrimaries), slayerSidearms, CountOf(slayerSidearms),
        slayerGrenades, CountOf(slayerGrenades), slayerGadgets1, CountOf(slayerGadgets1), slayerGadgets2, CountOf(slayerGadgets2),
    };
    const LoadoutPool anchorPool = {
        anchorPrimaries, CountOf(anchorPrimaries), anchorSidearms, CountOf(anchorSidearms),
        anchorGrenades, CountOf(anchorGrenades), anchorGadgets1, CountOf(anchorGadgets1), anchorGadgets2, CountOf(anchorGadgets2),
    };
    const LoadoutPool flankerPool = {
        flankerPrimaries, CountOf(flankerPrimaries), flankerSidearms, CountOf(flankerSidearms),
        flankerGrenades, CountOf(flankerGrenades), flankerGadgets1, CountOf(flankerGadgets1), flankerGadgets2, CountOf(flankerGadgets2),
    };
    const LoadoutPool sniperPool = {
        sniperPrimaries, CountOf(sniperPrimaries), sniperSidearms, CountOf(sniperSidearms),
        sniperGrenades, CountOf(sniperGrenades), sniperGadgets1, CountOf(sniperGadgets1), sniperGadgets2, CountOf(sniperGadgets2),
    };
    const LoadoutPool supportPool = {
        supportPrimaries, CountOf(supportPrimaries), supportSidearms, CountOf(supportSidearms),
        supportGrenades, CountOf(supportGrenades), supportGadgets1, CountOf(supportGadgets1), supportGadgets2, CountOf(supportGadgets2),
    };
    const LoadoutPool sniperLobbyPool = {
        sniperLobbyPrimaries, CountOf(sniperLobbyPrimaries), sniperLobbySidearms, CountOf(sniperLobbySidearms),
        sniperLobbyGrenades, CountOf(sniperLobbyGrenades), sniperLobbyGadgets1, CountOf(sniperLobbyGadgets1), sniperLobbyGadgets2, CountOf(sniperLobbyGadgets2),
    };
    const LoadoutPool grenadierPool = {
        grenadierPrimaries, CountOf(grenadierPrimaries), grenadierSidearms, CountOf(grenadierSidearms),
        grenadierGrenades, CountOf(grenadierGrenades), grenadierGadgets1, CountOf(grenadierGadgets1), grenadierGadgets2, CountOf(grenadierGadgets2),
    };
    const LoadoutPool brawlerPool = {
        brawlerPrimaries, CountOf(brawlerPrimaries), brawlerSidearms, CountOf(brawlerSidearms),
        brawlerGrenades, CountOf(brawlerGrenades), brawlerGadgets1, CountOf(brawlerGadgets1), brawlerGadgets2, CountOf(brawlerGadgets2),
    };
    const LoadoutPool shotgunnerPool = {
        shotgunnerPrimaries, CountOf(shotgunnerPrimaries), shotgunnerSidearms, CountOf(shotgunnerSidearms),
        shotgunnerGrenades, CountOf(shotgunnerGrenades), shotgunnerGadgets1, CountOf(shotgunnerGadgets1), shotgunnerGadgets2, CountOf(shotgunnerGadgets2),
    };
    const LoadoutPool camperPool = {
        camperPrimaries, CountOf(camperPrimaries), camperSidearms, CountOf(camperSidearms),
        camperGrenades, CountOf(camperGrenades), camperGadgets1, CountOf(camperGadgets1), camperGadgets2, CountOf(camperGadgets2),
    };
    const LoadoutPool noobPool = {
        noobPrimaries, CountOf(noobPrimaries), noobSidearms, CountOf(noobSidearms),
        noobGrenades, CountOf(noobGrenades), noobGadgets1, CountOf(noobGadgets1), noobGadgets2, CountOf(noobGadgets2),
    };
    const LoadoutPool tryhardPool = {
        tryhardPrimaries, CountOf(tryhardPrimaries), tryhardSidearms, CountOf(tryhardSidearms),
        tryhardGrenades, CountOf(tryhardGrenades), tryhardGadgets1, CountOf(tryhardGadgets1), tryhardGadgets2, CountOf(tryhardGadgets2),
    };
}
