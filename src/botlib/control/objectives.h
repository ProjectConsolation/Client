#pragma once

namespace qos::bots
{
    enum Gametype
    {
        GametypeUnknown = 0,
        GametypeDm,
        GametypeTdm,
        GametypeKoth,
        GametypeAs,
        GametypeBe,
        GametypeOs,
        GametypeVs,
        GametypeCount,
    };

    enum ObjectiveRole
    {
        RoleNone = 0,
        RoleCapture,
        RoleDefend,
        RoleDefuse,
        RolePickup,
        RoleKill,
        RoleCount,
    };

    struct ObjectivePoint
    {
        int slot;
        int role;
        char label;
        float origin[3];
        int carrier;
        int node;
        int trigger;
    };

    void RefreshObjectives();
    void ForgetObjectives();

    Gametype CurrentGametype();
    const char* GametypeName();
    const char* RoleName(int role);

    bool IsObjectiveMode();
    bool IsTeamBased();

    int ObjectiveCount(int team);
    const ObjectivePoint& ObjectiveAt(int team, int index);
    const ObjectivePoint* FindObjective(int team, int slot);
    bool TryGetCompassCarrier(int team, int clientNum, float* outFeet);

    bool IsInsideUseTrigger(int trigger, const float* feet);
    bool TryGetUseTriggerCentre(int trigger, float* out);
    int UseTriggerNode(int trigger);
}
