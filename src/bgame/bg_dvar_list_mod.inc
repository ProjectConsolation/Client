// The dvars of the Client mod's movement features. The defaults are the stock game, but what the mod always does (the
// idle animation, no bob in the air) is on. The server's values go to the
// clients (flag 8), or their prediction would be wrong.
BG_DVAR_BOOL(bg_disableBarrierClips, false, 0x8, "Disable player collision with out of bound barriers")
BG_DVAR_ENUM(bg_elevators, 1, 0x8, "Elevator glitch: off, normal (stock) or easy", "off", "normal", "easy")
BG_DVAR_BOOL(bg_firstPersonIdleFix, true, 0x0, "Keep the first person idle animation while the player slides to a stop")
BG_DVAR_BOOL(bg_improvedMeleeLunge, false, 0x8, "Use COD4 distance-based melee launch speed")
BG_DVAR_BOOL(g_anyTwoWeapons, false, 0x8, "Carry any two weapons, also two primaries, and swap the held one for the one on the ground")
BG_DVAR_BOOL(pm_adsStopsSprint, false, 0x8, "Aiming ends sprint (0 = stock)")
BG_DVAR_BOOL(pm_adsExitOnDamage, true, 0x8, "Damage ends the use of a scope (0 keeps it)")
BG_DVAR_FLOAT(pm_airborneBobScale, 0.0f, 0.0f, 1.0f, 0x8, "Scale of the bob while in the air: 0 suppresses it, 1 is stock")
BG_DVAR_BOOL(pm_allowCover, true, 0x8, "Allow cover (0 ends it for those who are in it)")
BG_DVAR_INT(pm_allowProne, 2, 0, 2, 0x8, "Prone: 0 disabled, 1 with every weapon, 2 stock weapon rules")
BG_DVAR_BOOL(pm_climbFirstPerson, false, 0x8, "First person camera on ladders, ledges and pipes (0 = stock)")
BG_DVAR_BOOL(pm_mantleFirstPerson, false, 0x8, "First person camera while mantling (0 = stock)")
BG_DVAR_FLOAT(pm_noclipScale, 1.0f, 0.0f, 20.0f, 0x9, "Noclip movement speed multiplier")
BG_DVAR_BOOL(pm_noclipVertical, false, 0x8, "In noclip jump goes up and prone goes down")
BG_DVAR_BOOL(pm_legacySwitching, false, 0x8, "CoD4 weapon handling: rapid switching, no switch animation while sprinting, and sprinting does not interrupt the bolt")
