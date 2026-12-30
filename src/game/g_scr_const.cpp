// The strings that the code itself gives to scripts or gets from them.

#include "g_public.h"
#include "g_script.h"

namespace qos
{

// In the DLL each has its place in scr_const (from 0x11961D18). Here the code asks for them by name (SL_FindString), so
// they only have to be there, also when no script has the word in it.
static const char *const s_scriptConstants[] = {
    "", "abort", "active", "spineupper", "head", "head", "all", "alert_change", "alert_green", "alert_yellow",
    "alert_red", "animatepip_done", "engaged", "start_propagation", "stop_propagation", "start_ragdoll",
    "startaimingik", "anim_notetrack", "anim_jumpcut", "event_threat", "bad_path", "beam", "begin", "begin_firing",
    "begin_move", "begin_rotate", "begin_translate", "break_glass", "cancel_location", "all_cmds_done", "cmd_done",
    "cmd_started", "chase_route_done", "chase_too_close", "chase_too_far", "chase_too_far_timeout", "chase_within",
    "close_camera", "confirm_location", "current", "damage", "death", "detonate", "direct", "dlight", "done", "empty",
    "end", "end_firing", "end_move", "end_rotate", "end_translate", "entity", "explode", "facing_node", "failed",
    "failure", "fall", "fraction", "friendly", "glass", "goal", "goal_changed", "goal_yaw", "grenade",
    "grenade danger", "grenade_fire", "grenade_left", "grenade_pullback", "grenade_right", "grenade_throw",
    "info_notnull", "input_started", "interaction_started", "interaction_done", "interaction_pass",
    "interaction_fail", "interaction_boss_fail", "invalid", "invisible", "key1", "key2", "killanimscript", "ladder",
    "leave_cover", "ledge", "left", "light", "mantle", "movedone", "mousetrap", "noclass", "none", "normal",
    "phone_activated", "pipe", "player", "position", "projectile_impact", "prone", "quick_kill_start",
    "quick_kill_done", "right", "reload", "reload_start", "rocket", "rotatedone", "script_brushmodel", "script_model",
    "script_origin", "show_camera", "door_door", "snd_enveffectsprio_level", "snd_enveffectsprio_shellshock",
    "snd_busvolprio_level", "snd_busvolprio_stealth", "snd_busvolprio_sceneanim", "snd_busvolprio_holdbreath",
    "snd_busvolprio_pain", "snd_busvolprio_shellshock", "stand", "success", "suppression", "suppression_end",
    "surfacetype", "tag_aim", "tag_aim_animated", "tag_brass", "tag_butt", "tag_flash", "tag_flash_11", "tag_flash_2",
    "tag_flash_22", "tag_flash_3", "tag_flash_s", "tag_fx", "tag_knife_attach", "tag_knife_fx", "tag_laser_a",
    "tag_clip", "tag_origin", "tag_weapon", "tag_player", "tag_camera", "tag_weapon_right", "tag_gasmask", "tag_sync",
    "tag_utility", "tag_utility2", "tag_silencer", "tag_redlight", "tag_greenlight", "tag_ammo_1", "tag_ammo_2",
    "tag_ammo_3", "tag_ammo_4", "tag_ammo_5", "tag_ammo_6", "take_cover", "target_script_trigger", "tempEntity",
    "top", "touch", "transition", "traversal", "trigger", "trigger_clear_lookat", "trigger_use", "trigger_use_touch",
    "trigger_damage", "trigger_lookat", "trigger_radius", "truck_cam", "wallhug", "weapon_change", "weapon_fired",
    "worldspawn", "flashbang", "teargas", "flash", "smoke", "night_vision_on", "night_vision_off", "mainroot",
    "spinelower", "spinemid", "spineupper", "neck", "head", "l_clavicle", "l_upperarm", "l_forearm", "l_wrist",
    "r_clavicle", "r_upperarm", "r_forearm", "r_wrist", "l_thigh", "l__calf", "l_foot", "l_toe", "r_thigh", "r_calf",
    "r_foot", "r_toe", "stealth_start", "stealth_end", "cinematic_done", "clip_ctrl", "MOD_UNKNOWN",
    "MOD_PISTOL_BULLET", "MOD_RIFLE_BULLET", "MOD_GRENADE", "MOD_GRENADE_SPLASH", "MOD_PROJECTILE",
    "MOD_PROJECTILE_SPLASH", "MOD_MELEE", "MOD_HEAD_SHOT", "MOD_QK_NORMAL", "MOD_QK_SPECIAL", "MOD_PROXMINE",
    "MOD_COLLATERAL", "MOD_CONCUSSION_GRENADE", "MOD_FLASHBANG", "MOD_CRUSH", "MOD_TELEFRAG", "MOD_FALLING",
    "MOD_SUICIDE", "MOD_TRIGGER_HURT", "MOD_EXPLOSIVE", "MOD_IMPACT", "MOD_FORCE_EXPLOSION", "script_vehicle",
    "script_vehicle_collision", "script_vehicle_grind", "script_vehicle_collmap", "script_vehicle_corpse",
    "turret_fire", "turret_on_target", "turret_not_on_target", "turret_on_vistarget", "turret_no_vis",
    "turret_rotate_stopped", "turret_owner_damaged", "turret_deactivate", "turretstatechange", "turretownerchange",
    "reached_end_node", "reached_wait_node", "reached_wait_speed", "near_goal", "veh_collision",
    "veh_predictedcollision", "movie_finished", "tag_eye", "allies", "auto_change", "axis", "call_vote", "dead",
    "freelook", "intermission", "manual_change", "menuresponse", "pistol", "plane_waypoint", "playing", "spectator",
    "vote", "host_sucks_end_game", "tag_driver", "tag_passenger", "tag_gunner", "tag_wheel_front_left",
    "tag_wheel_front_right", "tag_wheel_back_left", "tag_wheel_back_right", "tag_wheel_middle_left",
    "tag_wheel_middle_right", "script_vehicle_collision", "script_vehicle_grind", "script_vehicle_collmap",
    "script_vehicle_corpse", "tag_detach", "tag_popout", "tag_body", "tag_turret", "tag_barrel", "tag_engine_left",
    "tag_engine_right", "front_left", "front_right", "back_left", "back_right", "tag_gunner_pov", "tag_weapon_hip",
    "tag_weapon_shoulder",
};
static_assert(sizeof(s_scriptConstants) / sizeof(s_scriptConstants[0]) == 297);

// jb_mp_s: 0x10458610
void GScr_LoadConsts()
{
    for (const char *name : s_scriptConstants)
        SL_GetString(name, 1);
}

} // namespace qos
