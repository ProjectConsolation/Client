#pragma once

#include <universal/q_shared.h>

// The part of the second flag word of a dvar (dvar_s + 0x0A in the DLL) that is known.
enum DvarConfigFlags : uint16_t
{
    // Saved in gfxConfig.cfg, which all players of the computer share, and not in the profile's config_mp.cfg.
    DVAR_CONFIG_MACHINE = 0x1,
    // Set on the dvars that need a vid_restart. The DLL never reads it.
    DVAR_CONFIG_UNKNOWN_2 = 0x2,
};

void __cdecl Dvar_AddConfigFlags(const dvar_s *dvar, uint16_t configFlags);
uint16_t __cdecl Dvar_GetConfigFlags(const dvar_s *dvar);
void __cdecl Dvar_ChangeResetValue(dvar_s *dvar, DvarValue value);
void __cdecl Dvar_ResetProfileDvars();

int __cdecl Dvar_WriteVariablesToBuffer(char *buffer, int bufferSize, uint16_t machineFlag);

extern const dvar_t *com_playerProfile;
extern const dvar_t *ui_playerProfileAlreadyChosen;

int __cdecl Com_BuildPlayerProfilePath(char *path, int pathSize, const char *format, ...);
int __cdecl Com_BuildPlayerProfilePathForPlayer(char *path, int pathSize, const char *playerName, const char *format, ...);
bool __cdecl Com_DoesPlayerProfileExist(const char *playerName);
bool __cdecl Com_NewPlayerProfile(const char *playerName);
bool __cdecl Com_HasPlayerProfileConfig();
void __cdecl Com_SetPlayerProfile(int localClientNum, const char *playerName);
void __cdecl Com_ChangePlayerProfile(int localClientNum, const char *playerName);
void __cdecl Com_RestorePlayerProfile();
void __cdecl Com_InitPlayerProfiles(int localClientNum);
void __cdecl Com_ExecStartupConfigs(int localClientNum, const char *configFile);

bool __cdecl Com_DoesGpuStringMatch(const char *find, const char *ref);
