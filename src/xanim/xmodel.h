#pragma once

// Questions about a model that do not need an object: bones, levels of detail, surfaces and collision.

#include "database/zone/load_model.h"
#include "qcommon/cm_tracebox.h"
#include "xanim.h"

namespace qos
{

// The bind pose offset of a bone that has a parent, child counted without the root bones.
// The zone keeps 4 floats for each of these bones, but the DLL reads them 3 by 3 (0x1033B500), so the
// declaration in load_model.h must not be indexed by bone.
inline const float *XModelGetLocalTrans(const XModel *model, int32_t child)
{
    return &model->trans[0][0] + 3 * child;
}

inline int32_t XModelNumBones(const XModel *model)
{
    return model->numBones;
}
inline const DObjAnimMat *XModelGetBasePose(const XModel *model)
{
    return model->baseMat;
}
bool XModelBad(const XModel *model);
// *index: the bone, with offset added.
bool XModelGetBoneIndex(const XModel *model, uint32_t name, int32_t offset, uint8_t *index);
// The box of the collision surfaces, turned by axis. False when the model has none.
bool XModelGetStaticBounds(const XModel *model, const float axis[3][3], float *mins, float *maxs);

// ---- levels of detail ----

// The renderer sets this for each view (0x103C6A20).
struct XModelLodParms
{
    float viewOrigin[3];
    float scale;
    float scaleSq;
    float bias;
};
extern XModelLodParms g_xmodelLodParms;

// lodScale and lodBias: dvars r_lodScale (1) and r_lodBias (0).
void XModelSetLodParms(const float *viewOrigin, float tanHalfFovY, float lodScale, float lodBias);
// What is compared with XModelLodInfo::dist: the distance as it would be with the field of view of 65 degrees.
float XModelGetLodDist(const float *origin);
// -1: too far to be drawn.
int32_t XModelGetLodForDist(const XModel *model, float dist);
// The LOD of each model of an object; scale: of the entity.
void DObjGetLods(const DObj_s *obj, const float *origin, float scale, int8_t *lods);

int32_t XModelGetSurfaces(const XModel *model, XSurface **surfaces, int32_t lod);
Material **XModelGetSkins(const XModel *model, int32_t lod);

// ---- collision ----

struct XModelTrace
{
    float fraction; // in: only nearer hits count
    float normal[3];
    int32_t surfaceFlags;
    int32_t contents;
};
// Against the triangles of the collision surfaces, in the bind pose. The bone that was hit, or -1.
int32_t XModelTraceLine(const XModel *model, XModelTrace *results, const float *localStart, const float *localEnd,
                        int32_t contentmask);
// The same in the pose of an object. boneMtxList: of the bones of this model.
int32_t XModelTraceLineAnimated(const DObj_s *obj, uint32_t modelIndex, int32_t baseBoneIndex, XModelTrace *results,
                                const DObjAnimMat *boneMtxList, const float *localStart, const float *localEnd,
                                int32_t contentmask);
// The bones such a trace needs.
void XModelTraceLineAnimatedPartBits(const DObj_s *obj, uint32_t modelIndex, int32_t baseBoneIndex,
                                     int32_t contentmask, uint32_t *partBits);

} // namespace qos
