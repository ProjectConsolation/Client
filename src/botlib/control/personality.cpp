#include "botlib/control/personality.h"
#include "botlib/control/loadouttable.h"
#include "botlib/control/state.h"

#include <cstring>

namespace qos::bots
{
    struct PersonalityRoll
    {
        static constexpr float wobbleRateMin    = 0.6f;
        static constexpr float wobbleRateMax    = 1.5f;
        static constexpr float turnShareMin     = 0.12f;
        static constexpr float turnShareMax     = 0.28f;
        static constexpr float turnRateScaleMin = 0.8f;
        static constexpr float turnRateScaleMax = 1.2f;
    };

    struct TraitBand
    {
        int min;
        int max;
    };

    struct ArchetypeDef
    {
        const char* name;
        int weight;
        TraitBand aggression;
        TraitBand caution;
        TraitBand objectiveDrive;
        TraitBand teamplay;
        TraitBand tricks;
        TraitBand grenadeHabit;
        TraitBand focus;
        TraitBand sightDiscipline;
        TraitBand sprintPercent;
        float hipScaleMin;
        float hipScaleMax;
        int quickscopePercent;
        float closeRange;
        float farRange;
        const LoadoutPool* pool;
    };


    static const ArchetypeDef archetypeTable[ArchetypeCount] = {
        { "rusher", 22,
          { 70, 95 }, { 5, 30 }, { 30, 60 }, { 20, 50 }, { 40, 90 }, { 30, 70 }, { 30, 60 }, { 20, 50 },
          { 55, 72 }, 1.1f, 1.5f, 0, 250.0f, 800.0f, &rusherPool },
        { "slayer", 28,
          { 45, 75 }, { 25, 55 }, { 30, 60 }, { 30, 60 }, { 20, 60 }, { 30, 70 }, { 45, 75 }, { 40, 70 },
          { 35, 55 }, 0.7f, 1.2f, 0, 400.0f, 1200.0f, &slayerPool },
        { "anchor", 14,
          { 15, 40 }, { 65, 95 }, { 50, 85 }, { 40, 70 }, { 5, 30 }, { 40, 80 }, { 60, 90 }, { 55, 85 },
          { 20, 38 }, 0.6f, 1.0f, 0, 500.0f, 1600.0f, &anchorPool },
        { "flanker", 12,
          { 55, 85 }, { 35, 65 }, { 20, 50 }, { 10, 40 }, { 30, 70 }, { 20, 50 }, { 40, 70 }, { 40, 70 },
          { 45, 62 }, 0.9f, 1.4f, 0, 300.0f, 1000.0f, &flankerPool },
        { "sniper", 16,
          { 20, 50 }, { 55, 90 }, { 15, 45 }, { 15, 45 }, { 20, 60 }, { 20, 50 }, { 60, 90 }, { 60, 90 },
          { 40, 58 }, 0.8f, 1.2f, 100, 500.0f, 2000.0f, &sniperPool },
        { "support", 8,
          { 25, 55 }, { 40, 70 }, { 55, 90 }, { 70, 100 }, { 10, 40 }, { 50, 90 }, { 40, 70 }, { 40, 70 },
          { 22, 42 }, 0.6f, 1.0f, 0, 500.0f, 1600.0f, &supportPool },
        { "grenadier", 6,
          { 40, 70 }, { 30, 60 }, { 20, 50 }, { 20, 50 }, { 10, 40 }, { 70, 100 }, { 40, 70 }, { 30, 60 },
          { 35, 55 }, 0.8f, 1.1f, 0, 350.0f, 1400.0f, &grenadierPool },
        { "brawler", 6,
          { 85, 100 }, { 0, 15 }, { 20, 50 }, { 10, 40 }, { 50, 90 }, { 30, 70 }, { 50, 80 }, { 20, 50 },
          { 85, 95 }, 1.5f, 1.5f, 0, 0.0f, 60.0f, &brawlerPool },
        { "shotgunner", 6,
          { 70, 95 }, { 5, 30 }, { 30, 60 }, { 20, 50 }, { 40, 80 }, { 30, 70 }, { 30, 60 }, { 20, 50 },
          { 55, 72 }, 1.2f, 1.5f, 0, 80.0f, 350.0f, &shotgunnerPool },
        { "camper", 6,
          { 5, 25 }, { 80, 100 }, { 30, 60 }, { 30, 60 }, { 0, 20 }, { 40, 70 }, { 70, 95 }, { 70, 95 },
          { 10, 25 }, 0.6f, 0.9f, 0, 500.0f, 1800.0f, &camperPool },
        { "noob", 8,
          { 40, 80 }, { 10, 50 }, { 10, 60 }, { 10, 50 }, { 0, 10 }, { 10, 50 }, { 10, 40 }, { 5, 30 },
          { 40, 70 }, 1.0f, 1.6f, 0, 150.0f, 900.0f, &noobPool },
        { "tryhard", 6,
          { 75, 100 }, { 15, 40 }, { 30, 70 }, { 20, 50 }, { 85, 100 }, { 50, 90 }, { 60, 90 }, { 60, 90 },
          { 45, 65 }, 0.9f, 1.3f, 0, 250.0f, 900.0f, &tryhardPool },
    };


    const char* ArchetypeName(int archetype)
    {
        if (archetype < 0 || archetype >= ArchetypeCount)
        {
            return "?";
        }
        return archetypeTable[archetype].name;
    }


    static int RollBand(const TraitBand& band)
    {
        return IrandMs(band.min, band.max);
    }


    template <typename T>
    static const T& Draw(const T* picks, int count)
    {
        int total = 0;
        for (int i = 0; i < count; ++i)
        {
            total += picks[i].weight;
        }
        int roll = static_cast<int>(NextRand() % static_cast<unsigned int>(total > 0 ? total : 1));
        for (int i = 0; i < count; ++i)
        {
            roll -= picks[i].weight;
            if (roll < 0)
            {
                return picks[i];
            }
        }
        return picks[count - 1];
    }


    static const char* DrawAttachment(const WeaponPick& weapon)
    {
        int count = 0;
        while (count < 4 && weapon.attachments[count].weight > 0)
        {
            ++count;
        }
        if (count == 0)
        {
            return nullptr;
        }
        return Draw(weapon.attachments, count).name;
    }


    static void RollLoadout(const LoadoutPool& pool, Loadout* out)
    {
        *out = {};
        const WeaponPick& primary = Draw(pool.primaries, pool.primaryCount);
        out->primary = primary.name;
        out->primaryAttachment = DrawAttachment(primary);

        const WeaponPick& sidearm = Draw(pool.sidearms, pool.sidearmCount);
        out->sidearm = sidearm.name;
        out->sidearmAttachment = DrawAttachment(sidearm);

        out->grenades[0] = Draw(pool.grenades, pool.grenadeCount).name;
        out->gadgets[0] = Draw(pool.gadgets1, pool.gadget1Count).name;
        out->gadgets[1] = Draw(pool.gadgets2, pool.gadget2Count).name;
    }


    bool HasGadget(const Loadout& loadout, const char* gadget)
    {
        for (const char* held : loadout.gadgets)
        {
            if (held && gadget && std::strcmp(held, gadget) == 0)
            {
                return true;
            }
        }
        return false;
    }


    static const char* NameOrNone(const char* name)
    {
        return name ? name : "none";
    }


    static int SettingStamp()
    {
        return tuning.botClass + tuning.sniperLobby * 1000;
    }


    bool PersonalitySettingChanged(int clientNum)
    {
        return bots[clientNum].personalitySettingSeen != SettingStamp();
    }


    void RollPersonality(int clientNum)
    {
        BotState& bot = bots[clientNum];
        bot.personalitySettingSeen = SettingStamp();

        const bool sniperLobby = tuning.sniperLobby != 0;
        int archetype = ArchetypeSniper;
        if (!sniperLobby)
        {
            const int forced = tuning.botClass;
            if (forced >= 1 && forced <= ArchetypeCount)
            {
                archetype = forced - 1;
            }
            else
            {
                int totalWeight = 0;
                for (const ArchetypeDef& def : archetypeTable)
                {
                    totalWeight += def.weight;
                }
                int roll = static_cast<int>(NextRand() % static_cast<unsigned int>(totalWeight));
                archetype = ArchetypeCount - 1;
                for (int k = 0; k < ArchetypeCount; ++k)
                {
                    roll -= archetypeTable[k].weight;
                    if (roll < 0)
                    {
                        archetype = k;
                        break;
                    }
                }
            }
        }

        const ArchetypeDef& def = archetypeTable[archetype];
        Personality& p = bot.personality;
        p.archetype = archetype;
        p.aggression = RollBand(def.aggression);
        p.caution = RollBand(def.caution);
        p.objectiveDrive = RollBand(def.objectiveDrive);
        p.teamplay = RollBand(def.teamplay);
        p.tricks = RollBand(def.tricks);
        p.grenadeHabit = RollBand(def.grenadeHabit);
        p.focus = RollBand(def.focus);
        p.sightDiscipline = RollBand(def.sightDiscipline);
        p.sprintPercent = RollBand(def.sprintPercent);
        p.hipScale = Flrand(def.hipScaleMin, def.hipScaleMax);
        p.closeRange = def.closeRange;
        p.farRange = def.farRange;
        p.wobblePhase = Flrand(0.0f, 6.2831853f);
        p.wobbleYawRate = Flrand(PersonalityRoll::wobbleRateMin, PersonalityRoll::wobbleRateMax);
        p.wobblePitchRate = Flrand(PersonalityRoll::wobbleRateMin, PersonalityRoll::wobbleRateMax);
        p.turnShare = Flrand(PersonalityRoll::turnShareMin, PersonalityRoll::turnShareMax);
        p.turnRateScale = Flrand(PersonalityRoll::turnRateScaleMin, PersonalityRoll::turnRateScaleMax);
        p.isMeleeOnly = archetype == ArchetypeBrawler;
        p.isNoob = archetype == ArchetypeNoob;
        p.holdsSecondary = archetype == ArchetypeBrawler || archetype == ArchetypeShotgunner;

        p.isQuickscoper = RollPercent(def.quickscopePercent);

        if (p.isQuickscoper)
        {
            p.aggression = IrandMs(55, 90);
            p.caution = IrandMs(15, 45);
            p.tricks = IrandMs(60, 100);
            p.sprintPercent = IrandMs(45, 62);
        }

        if (sniperLobby)
        {
            p.isQuickscoper = true;
            p.aggression = IrandMs(60, 95);
            p.caution = IrandMs(10, 40);
            p.tricks = IrandMs(70, 100);
            p.sprintPercent = IrandMs(45, 62);
            RollLoadout(sniperLobbyPool, &bot.loadout);
        }
        else
        {
            RollLoadout(*def.pool, &bot.loadout);
        }

        p.grenadesPerLife = 1 + p.grenadeHabit / 35;
        if (sniperLobby)
        {
            p.isMeleeOnly = false;
            p.holdsSecondary = false;
            p.isNoob = false;
        }
        bot.basePersonality = p;
        bot.hasBasePersonality = true;

        BotLog("personality client %d %s%s agg %d cau %d obj %d team %d tricks %d nade %d focus %d sight %d sprint %d hip %.2f loadout %s/%s %s/%s %s %s %s",
            clientNum, def.name, p.isQuickscoper ? " quickscoper" : "",
            p.aggression, p.caution, p.objectiveDrive, p.teamplay, p.tricks, p.grenadeHabit, p.focus,
            p.sightDiscipline, p.sprintPercent, p.hipScale,
            bot.loadout.primary, NameOrNone(bot.loadout.primaryAttachment),
            bot.loadout.sidearm, NameOrNone(bot.loadout.sidearmAttachment),
            NameOrNone(bot.loadout.grenades[0]), NameOrNone(bot.loadout.gadgets[0]), NameOrNone(bot.loadout.gadgets[1]));
    }


    void RerollLoadout(int clientNum)
    {
        BotState& bot = bots[clientNum];
        if (tuning.sniperLobby != 0)
        {
            RollLoadout(sniperLobbyPool, &bot.loadout);
        }
        else
        {
            RollLoadout(*archetypeTable[bot.personality.archetype].pool, &bot.loadout);
        }
        BotLog("class client %d changes to %s/%s %s/%s %s %s %s", clientNum,
            bot.loadout.primary, NameOrNone(bot.loadout.primaryAttachment),
            bot.loadout.sidearm, NameOrNone(bot.loadout.sidearmAttachment),
            NameOrNone(bot.loadout.grenades[0]), NameOrNone(bot.loadout.gadgets[0]), NameOrNone(bot.loadout.gadgets[1]));
    }
}
