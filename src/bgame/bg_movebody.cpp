// Carrying a body.

#include "bg_local.h"

namespace qos
{

using namespace bg_math;

// jb_mp_s: 0x10212F70. Whether the body is still held; use drops it.
void MoveBody_Move(pmove_t *pm, playerState_t *ps)
{
    constexpr uint32_t USE_BUTTONS = BUTTON_USE | BUTTON_USE_RELOAD;

    const bool useDown = (pm->cmd.buttons & USE_BUTTONS) != 0;
    const bool usePressed = useDown && (pm->oldcmd.buttons & USE_BUTTONS) == 0;
    const bool interrupted = (ps->pm_flags & (PMF_TRAVERSING | PMF_FROZEN | PMF_UNKNOWN_40000 | PMF_CUSTOM_ANIM)) != 0 ||
        ps->pm_type == PM_UNKNOWN_7 || ps->pm_type == PM_UNKNOWN_10;

    if (ps->moveBodyState.useButtonUpRequired && !useDown)
        ps->moveBodyState.useButtonUpRequired = 0;

    if (interrupted || ps->moveBodyState.corpseID == ENTITYNUM_NONE ||
        (!ps->moveBodyState.useButtonUpRequired && usePressed))
    {
        ps->pm_flags &= ~PMF_MOVING_BODY;
        pm->cmd.buttons &= ~USE_BUTTONS;
    }
    else if (bgv.movebody_force_crouch.enabled)
    {
        BG_AddEvent(ps, EV_STANCE_FORCE_CROUCH, 0);
    }
}

} // namespace qos
