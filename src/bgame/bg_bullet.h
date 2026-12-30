#pragma once

// The parts of a shot that server and client work out alike.

#include <cstdint>

namespace qos
{

struct trace_t;

struct BulletFireParams
{
    int32_t weaponEntIndex;
    int32_t ignoreEntIndex;
    float damageMultiplier;
    int32_t methodOfDeath;
    float origStart[3];
    float start[3];
    float end[3];
    float dir[3];
};

// Where a bullet from bp->start along forward goes: sets end and dir. seed: the time of the shot.
void BG_SetBulletEndpos(BulletFireParams *bp, int32_t seed, float spread, const float *forward, const float *right,
    const float *up, float range);
// Goes on behind what was hit. false: it hits the map too flat to go through.
bool BG_AdvanceTrace(BulletFireParams *bp, const trace_t &trace, const float *hitPos, float distance);

} // namespace qos
