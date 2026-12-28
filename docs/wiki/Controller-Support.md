# Controller Support

Xbox and PlayStation controllers work in menus and matches. Plug the controller in and play; keyboard and mouse stay usable, and the button prompts follow whatever you used last.

| Controller | Status |
| :--- | :--- |
| Xbox and other XInput controllers | Supported |
| DualShock 4 and DualSense | Supported directly, still being tested over USB and Bluetooth |
| DirectInput-only controllers | Not supported. Use Steam Input or another XInput wrapper. |

## Settings

Open **OPTIONS > CONTROLS > CONTROLLER**, or use the console:

| Dvar | Default | Purpose |
| :--- | :--- | :--- |
| `gpad_enabled` | `1` | Turn controller input on or off |
| `gpad_sensitivity` | | Look sensitivity level |
| `input_viewSensitivity` | `1` | Extra sensitivity multiplier |
| `input_invertPitch` | `0` | Invert look |
| `gpad_buttonsConfig` | `buttons_default_alt` | Button layout |
| `gpad_sticksConfig` | `thumbstick_default` | Stick layout |
| `gpad_stick_deadzone_min` | `0.2` | Inner stick deadzone |
| `gpad_stick_deadzone_max` | `0.01` | Outer stick deadzone |
| `gpad_button_deadzone` | `0.13` | Trigger deadzone |
| `gpad_rumble` | `1` | Rumble |
| `ui_controllerIcons` | `auto` | Button icons: `auto`, `xbox` or `ps3` |

Choosing a button layout replaces your controller bindings, but not your keyboard and mouse bindings. Tactical swaps melee and stance; the Alt layouts swap the grenade shoulder buttons.

## Menu Buttons

| Button | Action |
| :--- | :--- |
| A / Cross | Confirm |
| B / Circle | Back |
| X / Square | Refresh, or the leaderboard filter |
| Y / Triangle | Toggle gold plating, kick player, or next leaderboard |
| LB, RB / L1, R1 | Vote for map 1 or 2 in the match lobby |

The mouse cursor hides while you use the controller and returns when you move the mouse. To force one icon style, use **CONTROLLER ICONS** in the controller settings.

## Common Problems

- **PlayStation controller shows Xbox icons:** it runs through a wrapper such as Steam Input or DS4Windows. Use `seta ui_controllerIcons ps3`.
- **Not detected:** run `controller_status` in the [console](Console.md). It lists the connected controllers and the active input.
- **Crouch and prone:** tap the stance button to crouch, hold it to go prone.
- **Cannot join a match:** analog movement needs the same Consolation version on the server and every client.

Implementation details are in [Controller Notes](Controller-Notes.md).

## Credits

Controller support builds on work by Wroyca, and on IW3SP and IW4x research. The menu acceleration is by not-czar.
