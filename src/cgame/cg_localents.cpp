// Things that only this client knows of and that live for a short time. In QoS these are the tracers.
// cgame/cg_localents.cpp of the original.

#include "cg_local.h"
#include "cg_math.h"

#include <EffectsCore/fx_beam.h>
#include <EffectsCore/fx_draw.h>
#include <qcommon/cm_public.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

constexpr int32_t MAX_LOCAL_ENTITIES = 128;

struct localEntity_t
{
    localEntity_t *prev; // only for those in use
    localEntity_t *next;
    int32_t endTime;
    trajectory_t pos;
    float length; // of the whole flight of a tracer
};

static localEntity_t cg_localEntities[MAX_LOCAL_ENTITIES];
static localEntity_t cg_activeLocalEntities; // a ring; the newest is its next
static localEntity_t *cg_freeLocalEntities;

// jb_mp_s: 0x10289220
void CG_InitLocalEntities()
{
    cg_activeLocalEntities.prev = cg_activeLocalEntities.next = &cg_activeLocalEntities;
    cg_freeLocalEntities = cg_localEntities;
    for (int32_t i = 0; i < MAX_LOCAL_ENTITIES; ++i)
        cg_localEntities[i] = { nullptr, i + 1 < MAX_LOCAL_ENTITIES ? &cg_localEntities[i + 1] : nullptr };
}

static void CG_FreeLocalEntity(localEntity_t *le)
{
    le->prev->next = le->next;
    le->next->prev = le->prev;
    le->next = cg_freeLocalEntities;
    cg_freeLocalEntities = le;
}

// When all are in use, the oldest gives way. jb_mp_s: 0x10289280
static localEntity_t *CG_AllocLocalEntity()
{
    if (!cg_activeLocalEntities.next)
        CG_InitLocalEntities();
    if (!cg_freeLocalEntities)
        CG_FreeLocalEntity(cg_activeLocalEntities.prev);
    localEntity_t *const le = cg_freeLocalEntities;
    cg_freeLocalEntities = le->next;
    *le = {};
    le->next = cg_activeLocalEntities.next;
    le->prev = &cg_activeLocalEntities;
    cg_activeLocalEntities.next->prev = le;
    cg_activeLocalEntities.next = le;
    return le;
}

// A tracer that flies from start to end. jb_mp_s: 0x10296A00
void CG_SpawnTracer(const float *start, const float *end)
{
    float dir[3];
    Vec3Sub(end, start, dir);
    const float dist = Vec3Normalize(dir);
    if (dist == 0.0f || cgv.cg_tracerSpeed.value <= 0.0f)
        return;
    localEntity_t *const le = CG_AllocLocalEntity();
    int32_t startTime = cg.time - cg.frametime / 4;
    if (cg.frametime > 0)
        startTime -= std::rand() % cg.frametime / 4;
    le->endTime = (int32_t)(dist * 1000.0 / cgv.cg_tracerSpeed.value + startTime);
    le->length = dist;
    le->pos.trType = TR_LINEAR;
    le->pos.trTime = startTime;
    Vec3Copy(start, le->pos.trBase);
    Vec3Scale(dir, cgv.cg_tracerSpeed.value, le->pos.trDelta);
}

// A far tracer is made wider, so that it can still be seen. From 0x102983F0
static float CG_ScaleTracer(const float *point)
{
    const float maxScale = cgv.cg_tracerScale.value;
    if (maxScale == 1.0f)
        return 1.0f;
    const float dist = std::sqrt(Vec3DistanceSq(cg.refdef.vieworg, point)) - cgv.cg_tracerScaleMinDist.value;
    if (dist <= 0.0f)
        return 1.0f;
    const float range = cgv.cg_tracerScaleDistRange.value;
    return range <= 0.0f ? maxScale : std::min(std::max(dist / range * maxScale, 1.0f), maxScale);
}

// The beam of a laser sight. No weapon of the stock multiplayer files has one, so it needs cg_laserForceOn.
// jb_mp_s: 0x10455CB0, 0x10455700
void CG_Laser_Add(const centity_t *cent, DObj_s *obj, const cpose_t *pose)
{
    uint8_t boneIndex = 0xFE;
    if (!DObjGetBoneIndex(obj, cgi.internString("tag_laser_a"), &boneIndex))
    {
        boneIndex = 0xFE;
        if (!DObjGetBoneIndex(obj, cgi.internString("tag_flash"), &boneIndex))
            return;
    }
    float axis[3][3], start[3], end[3];
    if (DObjGetBoneAlpha(obj, boneIndex) == 0.0f || !CG_DObjGetWorldBoneMatrix(pose, obj, boneIndex, axis, start))
        return;
    const bool isDebug = cgv.cg_debuglaser.enabled;
    const bool inCover = !isDebug && cent->currentState.u.player.coverStateFlags & 1;
    const float range = inCover ? cgv.cg_laserRangePlayerCover.value : cgv.cg_laserRangePlayer.value;
    static const float noSize[3] = {};
    constexpr uint32_t laserMask = 41969713;
    Vec3Mad(start, range, axis[0], end);
    trace_t trace;
    cgi.trace(&trace, start, noSize, noSize, end, cent->nextState.number, laserMask);
    float length = trace.fraction * range;
    if (inCover)
        length *= 0.5f;

    FxBeam beam{};
    Vec3Copy(start, beam.begin);
    Vec3Mad(start, length - cgv.cg_laserEndOffset.value, axis[0], beam.end);
    float brightness = cgv.cg_laser_override_brightness.value;
    if (brightness <= 0.0f)
        brightness = isDebug ? 1.0f - trace.fraction : 0.0f;
    std::memset(beam.beginColor, 0xFF, sizeof(beam.beginColor));
    std::memset(beam.endColor, 0xFF, sizeof(beam.endColor));
    beam.endColor[3] = (uint8_t)std::clamp((int32_t)(brightness * 255.0f), 0, 255);
    beam.beginRadius = cgv.cg_laserRadius.value;
    const float distance = std::sqrt(Vec3DistanceSq(cg.refdef.viewOffset, beam.end));
    beam.endRadius = (float)(distance * cgv.cg_laserFlarePct.value * 0.009999999776482582 + 1.0) * beam.beginRadius;
    beam.material = cgMedia.laserMaterial;
    beam.segmentCount = 1;
    cgi.addBeam(beam);

    if (isDebug && cgi.addPostLight && cgMedia.laserLightMaterial)
    {
        float beginOffset = cgv.cg_laserLightBeginOffset.value;
        float endOffset = length - cgv.cg_laserLightEndOffset.value;
        if (endOffset - beginOffset < 4.0f)
        {
            const float mid = (beginOffset + endOffset) * 0.5f;
            beginOffset = mid - 2.0f;
            endOffset = mid + 2.0f;
        }
        FxPostLight postLight{};
        Vec3Mad(start, beginOffset, axis[0], postLight.begin);
        Vec3Mad(start, endOffset, axis[0], postLight.end);
        const float flareScale = (float)(distance * cgv.cg_laserFlarePct.value * 0.009999999776482582 + 1.0);
        postLight.radius = cgv.cg_laserLightRadius.value * std::min(flareScale, 1.0f);
        std::memset(postLight.color, 0xFF, sizeof(postLight.color));
        postLight.material = cgMedia.laserLightMaterial;
        cgi.addPostLight(postLight);
    }
}

// jb_mp_s: 0x10298CF0
static void CG_DrawTracer(const float *start, const float *end)
{
    FxBeam beam{};
    Vec3Copy(start, beam.begin);
    Vec3Copy(end, beam.end);
    for (int32_t i = 0; i < 4; ++i)
        beam.beginColor[i] = beam.endColor[i] = 0xFF;
    beam.beginRadius = cgv.cg_tracerwidth.value * CG_ScaleTracer(start);
    beam.endRadius = cgv.cg_tracerwidth.value * CG_ScaleTracer(end);
    beam.material = cgMedia.tracerMaterial;
    const float screwDist = cgv.cg_tracerScrewDist.value;
    if (screwDist > 0.0f)
        beam.segmentCount = (int32_t)(std::sqrt(Vec3DistanceSq(start, end)) * 8.0 / screwDist);
    beam.wiggleDist = cgv.cg_tracerScrewRadius.value;
    cgi.addBeam(beam);
}

// jb_mp_s: 0x10289320
static void CG_AddMovingTracer(const localEntity_t &le)
{
    float pos[3], dir[3], moved[3], end[3];
    cgi.evaluateTrajectory(&le.pos, cg.time, pos);
    Vec3NormalizeTo(le.pos.trDelta, dir);
    Vec3Sub(pos, le.pos.trBase, moved);
    const float length = std::min(le.length - Vec3Dot(moved, dir), cgv.cg_tracerlength.value);
    Vec3Mad(pos, length, dir, end);
    CG_DrawTracer(pos, end);
}

// jb_mp_s: 0x10289510
void CG_AddLocalEntityTracerBeams()
{
    for (localEntity_t *le = cg_activeLocalEntities.next; le && le != &cg_activeLocalEntities;)
    {
        localEntity_t *const next = le->next;
        if (cg.time < le->endTime && cg.time >= le->pos.trTime)
            CG_AddMovingTracer(*le);
        else
            CG_FreeLocalEntity(le);
        le = next;
    }
}

} // namespace qos
