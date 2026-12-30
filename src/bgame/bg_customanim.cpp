// An animation that a script plays on a player while he stands still. The names of the functions are ours.

#include "bg_local.h"

namespace qos
{

using namespace bg_math;

// CustomAnimState::flags
constexpr int32_t CUSTOMANIM_START = 0x1;
constexpr int32_t CUSTOMANIM_ACTIVE = 0x2;

// jb_mp_s: 0x101DBD60
bool CustomAnim_IsActive(const playerState_t *ps)
{
    return (ps->pm_flags & PMF_CUSTOM_ANIM) != 0 && (ps->customAnimState.flags & CUSTOMANIM_ACTIVE) != 0;
}

// jb_mp_s: 0x101DBFE0
void CustomAnim_Start(pmove_t *pm)
{
    playerState_t *const ps = pm->ps;
    CustomAnimState &state = ps->customAnimState;
    clientInfo_t *const ci = BG_ClientInfo(ps);
    state.flags &= ~(CUSTOMANIM_START | CUSTOMANIM_ACTIVE);
    if (state.customAnim)
    {
        state.yaw = ps->viewangles[YAW];
        ci->clientConditions[ANIM_COND_EVENT] = (uint32_t)state.customAnim;
        state.timer = BG_AnimScriptEvent(ps, ANIM_ET_SCRIPTEVENT, false, true);
        state.flags |= CUSTOMANIM_ACTIVE;
        ps->pm_flags |= PMF_CUSTOM_ANIM;
    }
    else
    {
        BG_ResetPlayerAnimation(bgs->getLocalClientNum(pm), pm->ps->clientNum, ci);
        ps->pm_flags &= ~PMF_CUSTOM_ANIM;
        ps->legsAnim = 0;
        ps->legsTimer = 0;
        ps->torsoAnim = 0;
        ps->torsoTimer = 0;
    }
}

// jb_mp_s: 0x101DBE80
void CustomAnim_Move(pmove_t *pm, pml_t *pml)
{
    playerState_t *const ps = pm->ps;
    CustomAnimState &state = ps->customAnimState;
    state.timer -= pml->msec;
    if (state.timer > 0)
    {
        BG_ClientInfo(ps)->clientConditions[ANIM_COND_EVENT] = (uint32_t)state.customAnim;
        BG_AnimScriptEvent(ps, ANIM_ET_SCRIPTEVENT, true, false);
    }
    else
    {
        ps->pm_flags &= ~PMF_CUSTOM_ANIM;
        state.flags &= ~CUSTOMANIM_ACTIVE;
    }
}

// jb_mp_s: 0x101DBD80
void CustomAnim_ClampView(playerState_t *ps)
{
    const float viewYaw = ps->viewangles[YAW];
    const double delta = AngleSubtract(ps->customAnimState.yaw, viewYaw);
    ps->delta_angles[YAW] = (float)(ps->delta_angles[YAW] + delta);
    ps->viewangles[YAW] = AngleNormalize360((float)(viewYaw + delta));
}

} // namespace qos
