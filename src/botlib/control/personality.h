#pragma once

namespace qos::bots
{
    enum Archetype
    {
        ArchetypeRusher = 0,
        ArchetypeSlayer,
        ArchetypeAnchor,
        ArchetypeFlanker,
        ArchetypeSniper,
        ArchetypeSupport,
        ArchetypeGrenadier,
        ArchetypeBrawler,
        ArchetypeShotgunner,
        ArchetypeCamper,
        ArchetypeNoob,
        ArchetypeTryhard,
        ArchetypeCount,
    };


    struct Loadout
    {
        const char* primary;
        const char* primaryAttachment;
        const char* sidearm;
        const char* sidearmAttachment;
        const char* grenades[3];
        const char* gadgets[2];
    };

    bool HasGadget(const Loadout& loadout, const char* gadget);


    struct Personality
    {
        int archetype;

        int aggression;
        int caution;
        int objectiveDrive;
        int teamplay;
        int tricks;
        int grenadeHabit;
        int focus;
        int sightDiscipline;

        int sprintPercent;
        float hipScale;
        bool isQuickscoper;
        float closeRange;
        float farRange;
        float wobblePhase;
        float wobbleYawRate;
        float wobblePitchRate;
        float turnShare;
        float turnRateScale;
        int grenadesPerLife;
        bool holdsSecondary;
        bool isMeleeOnly;
        bool isNoob;
    };


    const char* ArchetypeName(int archetype);

    void RollPersonality(int clientNum);
    bool PersonalitySettingChanged(int clientNum);
    void RerollLoadout(int clientNum);

    inline int ScaleByTrait(int percent, int trait)
    {
        const int scaled = percent * trait / 50;
        if (scaled > 100)
        {
            return 100;
        }
        return scaled;
    }
}
