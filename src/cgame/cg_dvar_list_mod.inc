// The dvars of the Client mod. The defaults are the stock game; Com_SetConsolationDefaults gives those of the mod when
// its files are used.
CG_DVAR_INT(cg_overheadNamesFont, 0, 0, 4, 0x81, 0, "Font of the names over heads: 0 stock, 1 normal, 2 big, 3 small, 4 bold")
CG_DVAR_FLOAT(cg_vm_fov, 0.0f, 0.0f, 160.0f, 0x1, 0, "Field of view of the weapon; 0 = stock. Aiming keeps its zoom")
CG_DVAR_BOOL(cl_drawping, false, 0x1, 0, "Show the ping in the scoreboard as a number (1) or as bars (0)")
CG_DVAR_BOOL(cg_reloadHint, false, 0x1, 0, "Show a text when the clip is low or empty")
CG_DVAR_BOOL(r_blur_extra, true, 0x1, 0, "Allow motion blur, also while falling and in the dash to cover")
