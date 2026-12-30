#pragma once

#include <cstdint>

namespace qos
{

struct DObj_s;
struct DObjAnimMat;
struct Material;
struct trace_t;
struct UiClientImports;

// Connects the client game with the client and the rest: docs/CGAME.md.
void CG_ConnectImports();
void CG_PrintSubtitle(const char *text, int32_t msec);
float CG_GetSubtitleMinTime(); // after Net_Connect and R_Init, before CL_Init
// The 3D view and the 2D parts of the client game. False when there is no game to draw.
bool CG_DrawGameView();
void CG_DrawScoreboard();                    // does nothing while it is closed
bool CG_ScoreboardKey(int32_t key, bool down); // true: the scoreboard used it
void CG_FillMenuImports(UiClientImports *imports); // what the menus ask about a match
void CG_PrintPlayer();                             // where the player is, for test runs

// What other systems ask about the entities of the client.
bool CG_GetEntityPose(int32_t entnum, float *origin, float *angles);
// For the sound system, which reads the table as it is: the own player's entry has his predicted place.
void CG_GetSoundEntityOrientation(int32_t entnum, float *origin, float (*axis)[3]);
int32_t CG_GetSoundEntityType(int32_t entnum);
DObjAnimMat *CG_CalcScenePose(void *pose, DObj_s *obj, uint32_t *partBits);
void CG_WorldTrace(trace_t *results, const float *start, const float *mins, const float *maxs, const float *end,
    int32_t passEntityNum, uint32_t contentMask);
// The colour that lights an effect at a point.
void CG_GetEffectLighting(const float *origin, float *rgb);
void CG_BulletTrace(trace_t *results, const float *start, const float *end, int32_t passEntityNum, uint32_t contentMask);
Material *CL_GetRankIcon(int32_t rank, int32_t prestige); // null when there is none

} // namespace qos
