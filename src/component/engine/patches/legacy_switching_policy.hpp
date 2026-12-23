#pragma once

namespace legacy_switching::policy
{
  constexpr bool sprint_animation(bool enabled, unsigned movement_flags)
  {
    return enabled && (movement_flags & 0x8000u) != 0;
  }

  constexpr bool cancelled_drop(unsigned old_state, unsigned current_weapon,
    unsigned requested_weapon, unsigned native_result_state)
  {
    return (old_state == 3 || old_state == 4) && current_weapon == requested_weapon
      && native_result_state == 0;
  }

  constexpr bool started_drop(unsigned old_state, unsigned native_result_state)
  {
    return old_state != 3 && old_state != 4
      && (native_result_state == 3 || native_result_state == 4);
  }

  constexpr unsigned force_idle(unsigned animation)
  {
    return ((animation & 0x200u) ^ 0x200u) | 1u;
  }
}
