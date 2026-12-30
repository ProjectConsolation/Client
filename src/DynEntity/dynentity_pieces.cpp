#include "dynentity.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

// The models that a destroyed dynamic entity falls into. They stay until the map ends.

namespace qos
{

constexpr int32_t MAX_BREAKABLE_PIECES = 100;

struct BreakablePiece
{
    const XModel *model;
    PhysObj *physObj;
    uint16_t lightingHandle;
};
static BreakablePiece s_pieces[MAX_BREAKABLE_PIECES];
static int32_t s_pieceCount;
static uintptr_t s_nextGeomId = 1; // 0x105762DC

void DynEntPieces_Reset() { s_pieceCount = 0; }

static void warn(const char *format, const char *name)
{
    char text[256];
    snprintf(text, sizeof(text), format, name);
    if (dynEntHooks.warning)
        dynEntHooks.warning(text);
}

// The direction of the hit, spread.
// jb_mp_s: 0x10426690
static phys_vec3 spread_dir(const float *hitDir, float fraction)
{
    phys_vec3 dir;
    for (int32_t i = 0; i < 3; ++i)
    {
        const float random = (float)rand() / 32767.0f * 2.0f - 1.0f;
        dir[i] = (random - hitDir[i]) * fraction + hitDir[i];
    }
    return dir;
}

// jb_mp_s: 0x104268D0 and 0x10426840
static bool spawn_piece(const XModel *model, const float *offset, const float *origin, const float axis[3][3], const float *hitPos, const float *hitDir)
{
    if (model->mins[0] == model->maxs[0] || model->mins[1] == model->maxs[1] || model->mins[2] == model->maxs[2])
    {
        warn("Failed to spawn pieces model '%s'.  No bounds.\n", model->name);
        return false;
    }
    if (s_pieceCount >= MAX_BREAKABLE_PIECES || !model->physPreset)
    {
        warn("Failed to spawn pieces model '%s'.  It is missing physics preset.\n", model->name);
        return false;
    }
    phys_mat44 mat;
    mat.x = phys_vec3(axis[0]);
    mat.y = phys_vec3(axis[1]);
    mat.z = phys_vec3(axis[2]);
    mat.w = phys_vec3(origin);
    const phys_vec3 position = phys_full_multiply(mat, phys_vec3(offset));
    float quat[4];
    phys_mat_to_quat(mat, quat);

    gjk_base_t *geom = Phys_CreateBoxGeom(model->mins, model->maxs, s_nextGeomId++, Phys_GetModelSurfaceType(model), false);
    PhysObj *obj = Phys_ObjCreate(PHYS_WORLD_FX, &position.x, quat, geom, model->physPreset, -1);
    if (!obj)
    {
        warn("Failed to create physics object for '%s'.\n", model->name);
        return false;
    }
    const float velocity[3] = {physDvars.piecesVelocity[0], physDvars.piecesVelocity[1],
                               physDvars.piecesVelocity[2] + model->physPreset->piecesUpwardVelocity};
    Phys_ObjSetVelocity(obj, velocity);
    Phys_ObjSetAngularVelocity(obj, physDvars.piecesAngularVelocity);
    const phys_vec3 dir = spread_dir(hitDir, model->physPreset->piecesSpreadFraction);
    Phys_ObjBulletImpact(obj, hitPos, &dir.x, physDvars.piecesImpactForce, model->physPreset->bulletForceScale);
    s_pieces[s_pieceCount++] = {model, obj, 0};
    return true;
}

// jb_mp_s: 0x10426C00
void DynEntPieces_SpawnPhysicsModels(const XModelPieces *pieces, const float *origin, const float axis[3][3], const float *hitPos, const float *hitDir)
{
    for (int32_t i = 0; i < pieces->numpieces; ++i)
    {
        if (pieces->pieces[i].model)
            spawn_piece(pieces->pieces[i].model, pieces->pieces[i].offset, origin, axis, hitPos, hitDir);
    }
}

// jb_mp_s: 0x104267A0
void DynEntPieces_AddDrawSurfs()
{
    if (!dynEntHooks.drawModel || !Phys_IsInitialized())
        return;
    for (int32_t i = 0; i < s_pieceCount; ++i)
    {
        GfxPlacement pose;
        Phys_ObjGetPose(s_pieces[i].physObj, pose.origin, pose.quat);
        dynEntHooks.drawModel(s_pieces[i].model, &pose, &s_pieces[i].lightingHandle);
    }
}

} // namespace qos
