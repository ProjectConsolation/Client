#include "r_state.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace qos
{

GfxCmdBufSourceState gfxCmdBufSourceState;
GfxCmdBufState gfxCmdBufState;
GfxCmdBufInput gfxCmdBufInput;

// 0x104BA66C
const int32_t g_surfTypeVertexDecl[DRAWSURF_TYPE_COUNT] = { 3, 1, 1, 3, 1, 1, 1, 18, 2, 3, 15 };

// 0x104BA818
const int32_t g_renderTargetViewportBehavior[R_RENDERTARGET_COUNT] = {
    1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 1, 1, 1, 1, 1, 0, 0, 0, 1, 1, 1, 1, 1, 1,
};

enum MaterialUpdateFrequency : uint8_t
{
    MTL_UPDATE_PER_PRIM = 0,
    MTL_UPDATE_PER_OBJECT = 1,
    MTL_UPDATE_RARELY = 2,
};

// 0x104BAC20
static const uint8_t s_codeConstUpdateFreq[CONST_SRC_CODE_COUNT] = {
    2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
    2, 2, 2, 1, 1, 2, 1, 2, 2, 2, 0, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1,
    0, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 0, 0, 0, 0, 0, 0, 0,
};

enum : uint32_t
{
    STATE_DEFAULT_0 = 0x18004800, // write all channels, no culling, no alpha test
    STATE_DEFAULT_1 = GFXS1_DEPTHTEST_DISABLE,
};

// ---- matrices ----

void MatrixIdentity44(GfxMatrix *out)
{
    *out = {};
    for (int32_t i = 0; i < 4; ++i)
        out->m[i][i] = 1.0f;
}

void MatrixMultiply44(const GfxMatrix &in1, const GfxMatrix &in2, GfxMatrix *out)
{
    GfxMatrix result;
    for (int32_t row = 0; row < 4; ++row)
        for (int32_t column = 0; column < 4; ++column)
            result.m[row][column] = (float)((double)in1.m[row][0] * in2.m[0][column] + (double)in1.m[row][1] * in2.m[1][column]
                + (double)in1.m[row][2] * in2.m[2][column] + (double)in1.m[row][3] * in2.m[3][column]);
    *out = result;
}

// jb_mp_s: 0x10268E70
void MatrixTranspose44(const GfxMatrix &in, GfxMatrix *out)
{
    GfxMatrix result;
    for (int32_t row = 0; row < 4; ++row)
        for (int32_t column = 0; column < 4; ++column)
            result.m[row][column] = in.m[column][row];
    *out = result;
}

// One term of the adjugate: products of a pair of the other rows with the third element, first those that count and then
// those that are taken off. The DLL rounds in these places, and what comes from the inverse (the corners of the view for
// the sun's shadow map) depends on it.
static float GetCofactor(float a0, float b0, float a1, float b1, float a2, float b2, float c0, float d0, float c1, float d1, float c2, float d2)
{
    const float plus = (float)((double)a0 * b0 + (double)a1 * b1 + (double)a2 * b2);
    return (float)(plus - ((double)c0 * d0 + (double)c1 * d1 + (double)c2 * d2));
}

// jb_mp_s: 0x10268010
void MatrixInverse44(const GfxMatrix &in, GfxMatrix *out)
{
    const float *a = in.m[0], *b = in.m[1], *c = in.m[2], *d = in.m[3];
    float r[16];
    {
        const float cd = c[2] * d[3], dc = c[3] * d[2], bd = b[2] * d[3], db = b[3] * d[2], bc = b[2] * c[3], cb = b[3] * c[2];
        const float ad = a[2] * d[3], da = a[3] * d[2], ac = a[2] * c[3], ca = a[3] * c[2], ab = a[2] * b[3], ba = a[3] * b[2];
        r[0] = GetCofactor(db, c[1], cd, b[1], bc, d[1], bd, c[1], dc, b[1], cb, d[1]);
        r[1] = GetCofactor(ad, c[1], dc, a[1], ca, d[1], da, c[1], cd, a[1], ac, d[1]);
        r[2] = GetCofactor(da, b[1], bd, a[1], ab, d[1], ad, b[1], db, a[1], ba, d[1]);
        r[3] = GetCofactor(ac, b[1], cb, a[1], ba, c[1], ca, b[1], bc, a[1], ab, c[1]);
        r[4] = GetCofactor(bd, c[0], dc, b[0], cb, d[0], db, c[0], cd, b[0], bc, d[0]);
        r[5] = GetCofactor(cd, a[0], da, c[0], ac, d[0], dc, a[0], ad, c[0], ca, d[0]);
        r[6] = GetCofactor(db, a[0], ad, b[0], ba, d[0], bd, a[0], da, b[0], ab, d[0]);
        r[7] = GetCofactor(bc, a[0], ca, b[0], ab, c[0], cb, a[0], ac, b[0], ba, c[0]);
    }
    {
        const float cd = c[0] * d[1], dc = d[0] * c[1], bd = b[0] * d[1], db = d[0] * b[1], bc = b[0] * c[1], cb = c[0] * b[1];
        const float ad = a[0] * d[1], da = d[0] * a[1], ac = a[0] * c[1], ca = c[0] * a[1], ab = a[0] * b[1], ba = b[0] * a[1];
        r[8] = GetCofactor(db, c[3], cd, b[3], bc, d[3], dc, b[3], bd, c[3], cb, d[3]);
        r[9] = GetCofactor(dc, a[3], ad, c[3], ca, d[3], da, c[3], cd, a[3], ac, d[3]);
        r[10] = GetCofactor(da, b[3], bd, a[3], ab, d[3], db, a[3], ad, b[3], ba, d[3]);
        r[11] = GetCofactor(cb, a[3], ac, b[3], ba, c[3], bc, a[3], ca, b[3], ab, c[3]);
        r[12] = GetCofactor(cb, d[2], bd, c[2], dc, b[2], bc, d[2], cd, b[2], db, c[2]);
        r[13] = GetCofactor(ac, d[2], cd, a[2], da, c[2], ca, d[2], ad, c[2], dc, a[2]);
        r[14] = GetCofactor(ad, b[2], ba, d[2], db, a[2], bd, a[2], ab, d[2], da, b[2]);
        r[15] = GetCofactor(bc, a[2], ab, c[2], ca, b[2], ac, b[2], ba, c[2], cb, a[2]);
    }
    float determinant = (float)((double)a[0] * r[0] + (double)r[1] * b[0] + (double)r[2] * c[0] + (double)r[3] * d[0]);
    if (determinant == 0.0f)
        determinant = 1.0f;
    const float scale = 1.0f / determinant;
    for (int32_t i = 0; i < 16; ++i)
        out->m[i / 4][i % 4] = r[i] * scale;
}

// The rotation and scale of 0x10385970.
void MatrixForPlacement(const GfxScaledPlacement &placement, GfxMatrix *out)
{
    const float x = placement.quat[0], y = placement.quat[1], z = placement.quat[2], w = placement.quat[3];
    const float xx = x * (x + x), xy = y * (x + x), xz = z * (x + x), xw = w * (x + x);
    const float yy = y * (y + y), yz = z * (y + y), yw = w * (y + y);
    const float zz = z * (z + z), zw = w * (z + z);
    const float scale = placement.scale;
    *out = {};
    out->m[0][0] = (1.0f - (zz + yy)) * scale;
    out->m[0][1] = (zw + xy) * scale;
    out->m[0][2] = (xz - yw) * scale;
    out->m[1][0] = (xy - zw) * scale;
    out->m[1][1] = (1.0f - (zz + xx)) * scale;
    out->m[1][2] = (yz + xw) * scale;
    out->m[2][0] = (yw + xz) * scale;
    out->m[2][1] = (yz - xw) * scale;
    out->m[2][2] = (1.0f - (yy + xx)) * scale;
    out->m[3][0] = placement.origin[0];
    out->m[3][1] = placement.origin[1];
    out->m[3][2] = placement.origin[2];
    out->m[3][3] = 1.0f;
}

// ---- code matrices ----

enum GfxCodeMatrixType : int32_t
{
    MATRIX_WORLD = 0,
    MATRIX_VIEW = 1,
    MATRIX_PROJECTION = 2,
    MATRIX_WORLD_VIEW = 3,
    MATRIX_VIEW_PROJECTION = 4,
    MATRIX_WORLD_VIEW_PROJECTION = 5,
    MATRIX_SHADOW_LOOKUP = 6,
    MATRIX_WORLD_OUTDOOR_LOOKUP = 7,
};

static GfxMatrix *GetMatrix(GfxCmdBufSourceState *source, GfxCodeMatrixType type)
{
    return &source->matrices[type * 4];
}

static uint16_t *GetMatrixConstVersion(GfxCmdBufSourceState *source, GfxCodeMatrixType type)
{
    return &source->constVersions[CONST_SRC_FIRST_CODE_MATRIX + type * 4];
}

static void SetMatrixCurrent(GfxCmdBufSourceState *source, GfxCodeMatrixType type)
{
    *GetMatrixConstVersion(source, type) = source->matrixVersions[type];
}

static void DirtyMatrices(GfxCmdBufSourceState *source, std::initializer_list<GfxCodeMatrixType> types)
{
    for (const GfxCodeMatrixType type : types)
        ++source->matrixVersions[type];
}

// Object matrices are relative to eyeOffset; this makes a matrix that is applied after them fit.
static void AddEyeOffset(const GfxCmdBufSourceState *source, GfxMatrix *matrix)
{
    const float *eye = source->eyeOffset;
    float row[4];
    for (int32_t column = 0; column < 4; ++column)
        row[column] = eye[0] * matrix->m[0][column] + eye[1] * matrix->m[1][column] + eye[2] * matrix->m[2][column]
            + eye[3] * matrix->m[3][column];
    memcpy(matrix->m[3], row, sizeof(row));
}

static GfxMatrix GetAbsoluteWorldMatrix(const GfxCmdBufSourceState *source)
{
    GfxMatrix world = source->matrices[MATRIX_WORLD * 4];
    for (int32_t i = 0; i < 3; ++i)
        world.m[3][i] += source->eyeOffset[i];
    return world;
}

GfxViewModelFov g_viewModelFov;

static void ApplyViewModelFov(GfxMatrix *projection)
{
    const GfxViewModelFov wanted = g_viewModelFov;
    if (wanted.fov < 1.0f || projection->m[1][1] <= 0.0f)
        return;
    const float scaleY = 1.0f / (0.75f * std::tan(wanted.fov * 0.00872664626f));
    const float ratio = 1.0f + (scaleY / projection->m[1][1] - 1.0f) * (1.0f - wanted.adsFraction);
    projection->m[0][0] *= ratio;
    projection->m[1][1] *= ratio;
}

// jb_mp_s: 0x103868F0
static void R_DeriveProjectionMatrix(GfxCmdBufSourceState *source)
{
    GfxMatrix *projection = GetMatrix(source, MATRIX_PROJECTION);
    *projection = source->viewParms.projectionMatrix;
    if (source->depthHackFlags == 2)
    {
        projection->m[3][2] = source->viewParms.depthHackNearClip;
        ApplyViewModelFov(projection);
    }
    SetMatrixCurrent(source, MATRIX_PROJECTION);
}

// jb_mp_s: 0x10387040
static void R_DeriveViewMatrix(GfxCmdBufSourceState *source)
{
    GfxMatrix *view = GetMatrix(source, MATRIX_VIEW);
    *view = source->viewParms.viewMatrix;
    AddEyeOffset(source, view);
    SetMatrixCurrent(source, MATRIX_VIEW);
}

// jb_mp_s: 0x10386940
static void R_DeriveWorldViewMatrix(GfxCmdBufSourceState *source)
{
    MatrixMultiply44(GetAbsoluteWorldMatrix(source), source->viewParms.viewMatrix, GetMatrix(source, MATRIX_WORLD_VIEW));
    SetMatrixCurrent(source, MATRIX_WORLD_VIEW);
}

// jb_mp_s: 0x10387D50
static void R_DeriveViewProjectionMatrix(GfxCmdBufSourceState *source)
{
    GfxMatrix *viewProjection = GetMatrix(source, MATRIX_VIEW_PROJECTION);
    if (source->depthHackFlags == 2)
    {
        if (*GetMatrixConstVersion(source, MATRIX_PROJECTION) != source->matrixVersions[MATRIX_PROJECTION])
            R_DeriveProjectionMatrix(source);
        MatrixMultiply44(source->viewParms.viewMatrix, *GetMatrix(source, MATRIX_PROJECTION), viewProjection);
    }
    else
    {
        *viewProjection = source->viewParms.viewProjectionMatrix;
    }
    AddEyeOffset(source, viewProjection);
    SetMatrixCurrent(source, MATRIX_VIEW_PROJECTION);
}

// jb_mp_s: 0x10389070
static void R_DeriveWorldViewProjectionMatrix(GfxCmdBufSourceState *source)
{
    GfxMatrix *worldViewProjection = GetMatrix(source, MATRIX_WORLD_VIEW_PROJECTION);
    if (source->depthHackFlags == 2)
    {
        if (*GetMatrixConstVersion(source, MATRIX_VIEW_PROJECTION) != source->matrixVersions[MATRIX_VIEW_PROJECTION])
            R_DeriveViewProjectionMatrix(source);
        MatrixMultiply44(*GetMatrix(source, MATRIX_WORLD), *GetMatrix(source, MATRIX_VIEW_PROJECTION), worldViewProjection);
    }
    else
    {
        MatrixMultiply44(GetAbsoluteWorldMatrix(source), source->viewParms.viewProjectionMatrix, worldViewProjection);
    }
    SetMatrixCurrent(source, MATRIX_WORLD_VIEW_PROJECTION);
}

// jb_mp_s: 0x10386700
static void R_DeriveShadowLookupMatrix(GfxCmdBufSourceState *source)
{
    GfxMatrix *shadowLookup = GetMatrix(source, MATRIX_SHADOW_LOOKUP);
    *shadowLookup = source->shadowLookupMatrix;
    AddEyeOffset(source, shadowLookup);
    SetMatrixCurrent(source, MATRIX_SHADOW_LOOKUP);
}

// jb_mp_s: 0x10389E40
static void R_DeriveCodeMatrix(GfxCmdBufSourceState *source, int32_t baseIndex)
{
    switch (baseIndex / 4)
    {
    case MATRIX_WORLD: break; // always set
    case MATRIX_VIEW: R_DeriveViewMatrix(source); break;
    case MATRIX_PROJECTION: R_DeriveProjectionMatrix(source); break;
    case MATRIX_WORLD_VIEW: R_DeriveWorldViewMatrix(source); break;
    case MATRIX_VIEW_PROJECTION: R_DeriveViewProjectionMatrix(source); break;
    case MATRIX_WORLD_VIEW_PROJECTION: R_DeriveWorldViewProjectionMatrix(source); break;
    case MATRIX_SHADOW_LOOKUP: R_DeriveShadowLookupMatrix(source); break;
    case MATRIX_WORLD_OUTDOOR_LOOKUP:
        // Made before by RB_PrepareOutdoorMatrix, as it needs the world. (0x10385D00)
        R_Error(GFX_ERR_DROP, "The outdoor lookup matrix was not made");
    default: break;
    }
}

// jb_mp_s: 0x10389EE0
const float *R_GetCodeMatrix(GfxCmdBufSourceState *source, uint32_t sourceIndex, uint32_t firstRow)
{
    const int32_t index = (int32_t)sourceIndex - CONST_SRC_FIRST_CODE_MATRIX;
    uint16_t *versions = &source->constVersions[CONST_SRC_FIRST_CODE_MATRIX];
    const uint16_t version = source->matrixVersions[index >> 2];
    GfxMatrix *matrices = source->matrices;
    const float *result = matrices[index].m[firstRow];
    if (versions[index] == version)
        return result;
    const int32_t baseIndex = index & ~3;
    if (versions[baseIndex] != version)
    {
        R_DeriveCodeMatrix(source, baseIndex);
        if (index == baseIndex)
            return result;
    }
    versions[index] = version;
    const int32_t transposeIndex = index ^ 2;
    if (versions[transposeIndex] == version)
    {
        MatrixTranspose44(matrices[transposeIndex], &matrices[index]);
        return result;
    }
    const int32_t inverseIndex = index ^ 1;
    if (versions[inverseIndex] != version)
    {
        MatrixTranspose44(matrices[baseIndex], &matrices[inverseIndex]);
        versions[inverseIndex] = version;
    }
    MatrixInverse44(matrices[inverseIndex], &matrices[index]);
    return result;
}

// ---- constants ----

void R_SetCodeConstant(GfxCmdBufSourceState *source, int32_t constant, float x, float y, float z, float w)
{
    float *value = source->input.consts[constant];
    value[0] = x;
    value[1] = y;
    value[2] = z;
    value[3] = w;
    ++source->constVersions[constant];
}

void R_SetCodeConstantFromVec4(GfxCmdBufSourceState *source, int32_t constant, const float *value)
{
    R_SetCodeConstant(source, constant, value[0], value[1], value[2], value[3]);
}

void R_UpdateCodeConstant(GfxCmdBufSourceState *source, int32_t constant, float x, float y, float z, float w)
{
    const float *value = source->input.consts[constant];
    if (value[0] != x || value[1] != y || value[2] != z || value[3] != w)
        R_SetCodeConstant(source, constant, x, y, z, w);
}

void R_SetCodeImageTexture(GfxCmdBufSourceState *source, MaterialTextureSource codeTexture, const GfxImage *image)
{
    source->input.codeImages[codeTexture].image = image;
}

// ---- views ----

// jb_mp_s: 0x103850E0
static void R_BeginView(GfxCmdBufSourceState *source)
{
    DirtyMatrices(source, { MATRIX_WORLD, MATRIX_VIEW, MATRIX_PROJECTION, MATRIX_VIEW_PROJECTION, MATRIX_WORLD_VIEW,
        MATRIX_WORLD_VIEW_PROJECTION, MATRIX_WORLD_OUTDOOR_LOOKUP });
    SetMatrixCurrent(source, MATRIX_WORLD);
    GfxMatrix *world = GetMatrix(source, MATRIX_WORLD);
    MatrixIdentity44(world);
    for (int32_t i = 0; i < 3; ++i)
        world->m[3][i] -= source->eyeOffset[i];
}

// jb_mp_s: 0x10385640
static void R_CmdBufSet2DMatrices(GfxCmdBufSourceState *source, const GfxViewport &viewport)
{
    const float invWidth = 1.0f / (float)viewport.width;
    const float invHeight = 1.0f / (float)viewport.height;
    GfxMatrix ortho{};
    ortho.m[0][0] = invWidth * 2.0f;
    ortho.m[1][1] = invHeight * -2.0f;
    // Half a pixel to the left and up: Direct3D 9 has pixel centres at whole numbers.
    ortho.m[3][0] = -1.0f - invWidth;
    ortho.m[3][1] = invHeight + 1.0f;
    ortho.m[3][2] = 1.0f;
    ortho.m[3][3] = 1.0f;
    MatrixIdentity44(&source->viewParms.viewMatrix);
    source->viewParms.projectionMatrix = ortho;
    source->viewParms.viewProjectionMatrix = ortho;
    source->viewParms.inverseViewProjectionMatrix = {};
    DirtyMatrices(source, { MATRIX_WORLD, MATRIX_VIEW, MATRIX_PROJECTION, MATRIX_VIEW_PROJECTION, MATRIX_WORLD_VIEW,
        MATRIX_WORLD_VIEW_PROJECTION, MATRIX_WORLD_OUTDOOR_LOOKUP });
    SetMatrixCurrent(source, MATRIX_WORLD);
    MatrixIdentity44(GetMatrix(source, MATRIX_WORLD));
}

static void ClearEyeOffset(GfxCmdBufSourceState *source)
{
    source->eyeOffset[0] = 0.0f;
    source->eyeOffset[1] = 0.0f;
    source->eyeOffset[2] = 0.0f;
    source->eyeOffset[3] = 1.0f;
}

// jb_mp_s: 0x10387660
void R_Set2D(GfxCmdBufSourceState *source)
{
    if (source->viewMode == VIEW_MODE_2D)
        return;
    source->viewMode = VIEW_MODE_2D;
    source->viewportIsDirty = true;
    ClearEyeOffset(source);
    R_CmdBufSet2DMatrices(source, R_GetViewport(source));
}

// jb_mp_s: 0x103875C0
void R_Set3D(GfxCmdBufSourceState *source)
{
    if (source->viewMode == VIEW_MODE_3D)
        return;
    if (!source->viewParms3D)
        R_Error(GFX_ERR_DROP, "3D drawing without a view");
    source->viewMode = VIEW_MODE_3D;
    source->viewParms = *source->viewParms3D;
    ClearEyeOffset(source);
    if (source->viewParms.origin[3] != 0.0f)
        memcpy(source->eyeOffset, source->viewParms.origin, sizeof(float) * 3);
    R_BeginView(source);
}

// jb_mp_s: 0x103B4D90 (without its flush of the tessellator)
void R_SetIdentity(GfxCmdBufSourceState *source, const GfxViewParms *identityViewParms)
{
    source->viewMode = VIEW_MODE_IDENTITY;
    source->viewParms = *identityViewParms;
    ClearEyeOffset(source);
    R_BeginView(source);
}

// jb_mp_s: 0x10385970
void R_SetObjectPlacement(GfxCmdBufSourceState *source, const GfxScaledPlacement *placement)
{
    if (source->objectPlacement == placement)
        return;
    DirtyMatrices(source, { MATRIX_WORLD, MATRIX_WORLD_VIEW, MATRIX_WORLD_VIEW_PROJECTION, MATRIX_WORLD_OUTDOOR_LOOKUP });
    SetMatrixCurrent(source, MATRIX_WORLD);
    GfxMatrix *world = GetMatrix(source, MATRIX_WORLD);
    MatrixForPlacement(*placement, world);
    for (int32_t i = 0; i < 3; ++i)
        world->m[3][i] -= source->eyeOffset[i];
    source->objectPlacement = placement;
}

// jb_mp_s: 0x10387C20
void R_SetGameTime(GfxCmdBufSourceState *source, float gameTime)
{
    const float fraction = gameTime - floorf(gameTime);
    const float angle = fraction * 6.2831855f;
    R_SetCodeConstant(source, CONST_SRC_CODE_GAMETIME, sinf(angle), cosf(angle), fraction, gameTime);
}

// jb_mp_s: 0x10387410
static void R_SetNearPlaneConstants(GfxCmdBufSourceState *source)
{
    const GfxMatrix &inverse = source->viewParms.inverseViewProjectionMatrix;
    const float *origin = source->viewParms.origin;
    const float scale = 1.0f / inverse.m[3][3];
    R_SetCodeConstant(source, CONST_SRC_CODE_NEARPLANE_ORG, inverse.m[3][0] * scale - origin[0],
        inverse.m[3][1] * scale - origin[1], inverse.m[3][2] * scale - origin[2], 0.0f);
    const float scaleX = scale + scale;
    R_SetCodeConstant(source, CONST_SRC_CODE_NEARPLANE_DX, inverse.m[0][0] * scaleX, inverse.m[0][1] * scaleX,
        inverse.m[0][2] * scaleX, 0.0f);
    R_SetCodeConstant(source, CONST_SRC_CODE_NEARPLANE_DY, inverse.m[1][0] * -scaleX, inverse.m[1][1] * -scaleX,
        inverse.m[1][2] * -scaleX, 0.0f);
}

// jb_mp_s: 0x10388730
void R_SetViewParmsForScene(GfxCmdBufSourceState *source, const GfxSceneDef *sceneDef, const GfxViewParms *viewParms)
{
    source->sceneDef = *sceneDef;
    source->viewParms3D = viewParms;
    memcpy(source->skinnedPlacement.origin, sceneDef->viewOffset, sizeof(sceneDef->viewOffset));
    source->viewMode = VIEW_MODE_NONE;
    R_Set3D(source);
    for (int32_t i = 0; i < 3; ++i)
        R_SetCodeConstant(source, CONST_SRC_CODE_VIEW_FORWARD + i, viewParms->axis[i][0], viewParms->axis[i][1],
            viewParms->axis[i][2], 0.0f);
    source->materialTime = 0.0f;
    R_SetGameTime(source, source->sceneDef.floatTime);
    R_SetNearPlaneConstants(source);
    R_SetCodeConstant(source, CONST_SRC_CODE_LOD_DISTANCE, 630.0f, 840.0f, 0.0f, 0.0f);
    R_SetCodeConstant(source, CONST_SRC_CODE_WATER_ORIGIN, 0.0f, 0.0f, 0.0f, 1.0f);

    struct WaterWave
    {
        const GfxDvar &angle, &wavelength, &amplitude, &phase, &steepness, &speed;
    };
    const WaterWave waves[4] = {
        { rdv.r_waterWave0Angle, rdv.r_waterWave0Wavelength, rdv.r_waterWave0Amplitude, rdv.r_waterWave0Phase, rdv.r_waterWave0Steepness, rdv.r_waterWave0Speed },
        { rdv.r_waterWave1Angle, rdv.r_waterWave1Wavelength, rdv.r_waterWave1Amplitude, rdv.r_waterWave1Phase, rdv.r_waterWave1Steepness, rdv.r_waterWave1Speed },
        { rdv.r_waterWave2Angle, rdv.r_waterWave2Wavelength, rdv.r_waterWave2Amplitude, rdv.r_waterWave2Phase, rdv.r_waterWave2Steepness, rdv.r_waterWave2Speed },
        { rdv.r_waterWave3Angle, rdv.r_waterWave3Wavelength, rdv.r_waterWave3Amplitude, rdv.r_waterWave3Phase, rdv.r_waterWave3Steepness, rdv.r_waterWave3Speed },
    };
    float phase[4];
    for (int32_t i = 0; i < 4; ++i)
    {
        const float angle = waves[i].angle.current.value * 0.017453292f;
        const float frequency = 6.2831855f / waves[i].wavelength.current.value;
        const float cosAngle = cosf(angle), sinAngle = sinf(angle);
        R_SetCodeConstant(source, CONST_SRC_CODE_WATER_WAVE_0 + i, frequency * cosAngle, frequency * sinAngle, cosAngle, sinAngle);
        // Deep water waves; 386.22 is gravity in inches.
        phase[i] = sqrtf(frequency * 386.22f) * source->sceneDef.floatTime * waves[i].speed.current.value + waves[i].phase.current.value;
    }
    R_SetCodeConstantFromVec4(source, CONST_SRC_CODE_WATER_PHASE, phase);
    R_SetCodeConstant(source, CONST_SRC_CODE_WATER_AMPLITUDE, waves[0].amplitude.current.value, waves[1].amplitude.current.value,
        waves[2].amplitude.current.value, waves[3].amplitude.current.value);
    R_SetCodeConstant(source, CONST_SRC_CODE_WATER_STEEPNESS, waves[0].steepness.current.value, waves[1].steepness.current.value,
        waves[2].steepness.current.value, waves[3].steepness.current.value);
}

// jb_mp_s: 0x10385200
void R_SetViewportValues(GfxCmdBufSourceState *source, int32_t x, int32_t y, int32_t width, int32_t height)
{
    source->sceneViewport = { x, y, width, height };
    source->viewMode = VIEW_MODE_NONE;
    source->viewportIsDirty = true;
}

// jb_mp_s: 0x103852C0
GfxViewport R_GetViewport(const GfxCmdBufSourceState *source)
{
    GfxViewport viewport;
    if (source->viewportBehavior == GFX_USE_VIEWPORT_FULL)
        viewport = { 0, 0, source->renderTargetWidth, source->renderTargetHeight };
    else
        viewport = source->sceneViewport;
    const float scale = rdv.r_scaleViewport.current.value;
    if (source->viewMode != VIEW_MODE_2D && scale != 1.0f)
    {
        const float width = (float)viewport.width;
        const float height = (float)viewport.height;
        const double border = 1.0 - scale; // of both sides
        viewport.x += (int32_t)(width * border * 0.5);
        viewport.y += (int32_t)(height * border * 0.5);
        viewport.width = std::max((int32_t)((double)width * scale), 1);
        viewport.height = std::max((int32_t)((double)height * scale), 1);
    }
    return viewport;
}

// jb_mp_s: 0x10387870
void R_UpdateViewport(GfxCmdBufSourceState *source, const GfxViewport *viewport)
{
    const float width = (float)source->renderTargetWidth;
    const float height = (float)source->renderTargetHeight;
    const float invWidth = 1.0f / width;
    const float invHeight = 1.0f / height;
    const float halfWidth = (float)viewport->width * invWidth * 0.5f;
    const float halfHeight = (float)viewport->height * invHeight * 0.5f;
    source->viewportIsDirty = false;
    R_SetCodeConstant(source, CONST_SRC_CODE_RENDER_TARGET_SIZE, width, height, invWidth, invHeight);
    R_SetCodeConstant(source, CONST_SRC_CODE_CLIP_SPACE_LOOKUP_SCALE, halfWidth, -halfHeight, 0.0f, 1.0f);
    R_SetCodeConstant(source, CONST_SRC_CODE_CLIP_SPACE_LOOKUP_OFFSET,
        (float)viewport->x * invWidth + halfWidth + invWidth * 0.5f,
        (float)viewport->y * invHeight + halfHeight + invHeight * 0.5f, 0.0f, 0.0f);
}

// jb_mp_s: 0x10111A20
void R_HW_SetViewport(IDirect3DDevice9 *device, const GfxViewport *viewport, float nearValue, float farValue)
{
    const D3DVIEWPORT9 d3dViewport = { (DWORD)viewport->x, (DWORD)viewport->y, (DWORD)viewport->width,
        (DWORD)viewport->height, nearValue, farValue };
    device->SetViewport(&d3dViewport);
}

// jb_mp_s: 0x10385250
void R_SetViewport(GfxCmdBufState *state, const GfxViewport *viewport)
{
    if (!memcmp(&state->viewport, viewport, sizeof(*viewport)))
        return;
    state->viewport = *viewport;
    R_HW_SetViewport(state->prim.device, viewport, state->depthRangeNear, state->depthRangeFar);
}

// jb_mp_s: 0x10384F70
void R_ChangeDepthRange(GfxCmdBufState *state, GfxDepthRangeType type)
{
    if (state->depthRangeType == type)
        return;
    state->depthRangeType = type;
    // Only a new render target gives the full range. Here the DLL treats it like the view model.
    state->depthRangeNear = type == GFX_DEPTH_RANGE_SCENE ? DEPTH_RANGE_SPLIT : 0.0f;
    state->depthRangeFar = type == GFX_DEPTH_RANGE_SCENE ? 1.0f : DEPTH_RANGE_SPLIT;
    R_HW_SetViewport(state->prim.device, &state->viewport, state->depthRangeNear, state->depthRangeFar);
}

// ---- render targets ----

void R_SetRenderTargetSize(GfxCmdBufSourceState *source, GfxRenderTargetId target)
{
    source->viewportBehavior = (GfxViewportBehavior)g_renderTargetViewportBehavior[target];
    source->renderTargetWidth = (int32_t)gfxRenderTargets[target].width;
    source->renderTargetHeight = (int32_t)gfxRenderTargets[target].height;
}

// jb_mp_s: 0x10112050
static void R_HW_SetRenderTarget(GfxCmdBufState *state, GfxRenderTargetId target)
{
    IDirect3DDevice9 *device = state->prim.device;
    const GfxRenderTargetSurface &oldSurface = gfxRenderTargets[state->renderTargetId].surface;
    const GfxRenderTargetSurface &newSurface = gfxRenderTargets[target].surface;
    if (oldSurface.color != newSurface.color)
    {
        device->SetRenderTarget(0, newSurface.color);
        // Direct3D sets the viewport to the whole target.
        state->viewport = { 0, 0, state->source->renderTargetWidth, state->source->renderTargetHeight };
        state->depthRangeType = GFX_DEPTH_RANGE_FULL;
        state->depthRangeNear = 0.0f;
        state->depthRangeFar = 1.0f;
    }
    if (oldSurface.depthStencil != newSurface.depthStencil)
        device->SetDepthStencilSurface(newSurface.depthStencil);
}

// jb_mp_s: 0x10388F40
void R_SetRenderTarget(GfxCmdBufState *state, GfxRenderTargetId target)
{
    if (target == state->renderTargetId)
        return;
    if (gfxRenderTargets[target].image)
        R_UnbindImage(state, gfxRenderTargets[target].image);
    R_HW_SetRenderTarget(state, target);
    state->renderTargetId = target;
    state->source->viewMode = VIEW_MODE_NONE;
    state->source->viewportIsDirty = true;
}

// jb_mp_s: 0x10388EF0, 0x10388EB0
void R_ClearScreen(IDirect3DDevice9 *device, uint32_t whichToClear, const float *color, float depth, uint8_t stencil)
{
    device->Clear(0, nullptr, whichToClear, R_ConvertColorToBytes(color), depth, stencil);
}

// jb_mp_s: 0x103B3410
void R_CopyRenderTargetToImage(GfxCmdBufState *state, const GfxImage *image)
{
    IDirect3DSurface9 *surface = nullptr;
    ((IDirect3DTexture9 *)image->texture.basemap)->GetSurfaceLevel(0, &surface);
    if (!surface)
        return;
    state->prim.device->StretchRect(gfxRenderTargets[state->renderTargetId].surface.color, nullptr, surface, nullptr, D3DTEXF_LINEAR);
    surface->Release();
}

// ---- samplers ----

struct GfxSamplerFilter
{
    D3DTEXTUREFILTERTYPE min;
    D3DTEXTUREFILTERTYPE mag;
    int32_t maxAnisotropy;
};

// jb_mp_s: 0x10111690
static GfxSamplerFilter R_DecodeSamplerFilter(uint8_t samplerState)
{
    switch (samplerState & SAMPLER_FILTER_MASK)
    {
    case SAMPLER_FILTER_NEAREST: return { D3DTEXF_POINT, D3DTEXF_POINT, 1 };
    case SAMPLER_FILTER_LINEAR:
        if (samplerState & SAMPLER_MIPMAP_MASK)
            return { dx.linearMippedMinFilter, dx.linearMippedMagFilter, dx.linearMippedAnisotropy };
        return { dx.linearNonMippedMinFilter, dx.linearNonMippedMagFilter, 1 };
    case SAMPLER_FILTER_ANISO2X: return { dx.anisotropicMinFilter, dx.anisotropicMagFilter, dx.anisotropyFor2x };
    case SAMPLER_FILTER_ANISO4X: return { dx.anisotropicMinFilter, dx.anisotropicMagFilter, dx.anisotropyFor4x };
    default: return { D3DTEXF_LINEAR, D3DTEXF_LINEAR, 1 };
    }
}

// 0x104BA750: by dx.mipFilterMode, then by the mip bits of the sampler state (disabled, nearest, linear)
static const D3DTEXTUREFILTERTYPE s_mipFilterTable[4][4] = {
    { D3DTEXF_NONE, D3DTEXF_POINT, D3DTEXF_LINEAR, D3DTEXF_NONE },
    { D3DTEXF_NONE, D3DTEXF_LINEAR, D3DTEXF_LINEAR, D3DTEXF_NONE },
    { D3DTEXF_NONE, D3DTEXF_POINT, D3DTEXF_POINT, D3DTEXF_NONE },
    { D3DTEXF_NONE, D3DTEXF_NONE, D3DTEXF_NONE, D3DTEXF_NONE },
};

static D3DTEXTUREFILTERTYPE R_GetMipFilter(uint8_t samplerState)
{
    return s_mipFilterTable[dx.mipFilterMode & 3][(samplerState & SAMPLER_MIPMAP_MASK) >> SAMPLER_MIPMAP_SHIFT];
}

// jb_mp_s: 0x10111750
static void R_HW_SetSamplerState(IDirect3DDevice9 *device, uint32_t samplerIndex, uint8_t samplerState, uint8_t oldSamplerState)
{
    const uint8_t changed = samplerState ^ oldSamplerState;
    if (changed & SAMPLER_FILTER_MASK)
    {
        const GfxSamplerFilter filter = R_DecodeSamplerFilter(samplerState);
        const GfxSamplerFilter oldFilter = R_DecodeSamplerFilter(oldSamplerState);
        if (filter.min != oldFilter.min)
            device->SetSamplerState(samplerIndex, D3DSAMP_MINFILTER, filter.min);
        if (filter.mag != oldFilter.mag)
            device->SetSamplerState(samplerIndex, D3DSAMP_MAGFILTER, filter.mag);
        if (filter.maxAnisotropy != oldFilter.maxAnisotropy && filter.maxAnisotropy > 1)
            device->SetSamplerState(samplerIndex, D3DSAMP_MAXANISOTROPY, filter.maxAnisotropy);
    }
    if (changed & SAMPLER_MIPMAP_MASK)
        device->SetSamplerState(samplerIndex, D3DSAMP_MIPFILTER, R_GetMipFilter(samplerState));
    if (changed & SAMPLER_CLAMP_U)
        device->SetSamplerState(samplerIndex, D3DSAMP_ADDRESSU, samplerState & SAMPLER_CLAMP_U ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
    if (changed & SAMPLER_CLAMP_V)
        device->SetSamplerState(samplerIndex, D3DSAMP_ADDRESSV, samplerState & SAMPLER_CLAMP_V ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
    if (changed & SAMPLER_CLAMP_W)
        device->SetSamplerState(samplerIndex, D3DSAMP_ADDRESSW, samplerState & SAMPLER_CLAMP_W ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);
}

// jb_mp_s: 0x101118F0
static void R_HW_InitSamplerState(IDirect3DDevice9 *device, uint32_t samplerIndex)
{
    const GfxSamplerFilter filter = R_DecodeSamplerFilter(SAMPLER_FILTER_NEAREST);
    device->SetSamplerState(samplerIndex, D3DSAMP_MINFILTER, filter.min);
    device->SetSamplerState(samplerIndex, D3DSAMP_MAGFILTER, filter.mag);
    if (filter.maxAnisotropy > 1)
        device->SetSamplerState(samplerIndex, D3DSAMP_MAXANISOTROPY, filter.maxAnisotropy);
    device->SetSamplerState(samplerIndex, D3DSAMP_MIPFILTER, R_GetMipFilter(SAMPLER_FILTER_NEAREST));
    DWORD mipBias;
    static_assert(sizeof(mipBias) == sizeof(dx.mipBias));
    memcpy(&mipBias, &dx.mipBias, sizeof(mipBias));
    device->SetSamplerState(samplerIndex, D3DSAMP_MIPMAPLODBIAS, mipBias);
    device->SetSamplerState(samplerIndex, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
    device->SetSamplerState(samplerIndex, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
    device->SetSamplerState(samplerIndex, D3DSAMP_ADDRESSW, D3DTADDRESS_WRAP);
}

// jb_mp_s: 0x10385910
void R_SetSampler(uint32_t samplerIndex, GfxCmdBufState *state, uint8_t samplerState, const GfxImage *image)
{
    if (state->samplerTexture[samplerIndex] != image)
    {
        state->samplerTexture[samplerIndex] = image;
        state->prim.device->SetTexture(samplerIndex, (IDirect3DBaseTexture9 *)image->texture.basemap);
    }
    if (state->samplerState[samplerIndex] != samplerState)
    {
        R_HW_SetSamplerState(state->prim.device, samplerIndex, samplerState, state->samplerState[samplerIndex]);
        state->samplerState[samplerIndex] = samplerState;
    }
}

static uint32_t GetSamplerCount()
{
    return std::min(vidConfig.maxTextureMaps, MAX_SAMPLERS);
}

// jb_mp_s: 0x10387820
void R_UnbindImage(GfxCmdBufState *state, const GfxImage *image)
{
    for (uint32_t i = 0; i < GetSamplerCount(); ++i)
    {
        if (state->samplerTexture[i] != image)
            continue;
        state->samplerTexture[i] = nullptr;
        state->prim.device->SetTexture(i, nullptr);
    }
}

// jb_mp_s: 0x10385890
void R_UnbindAllImages(GfxCmdBufState *state)
{
    if (state->prim.indexBuffer)
        R_SetIndices(&state->prim, nullptr);
    R_ClearAllStreamSources(&state->prim);
    for (uint32_t i = 0; i < GetSamplerCount(); ++i)
    {
        state->samplerTexture[i] = nullptr;
        state->prim.device->SetTexture(i, nullptr);
    }
}

// jb_mp_s: 0x103AE740
void R_DisableSamplers()
{
    if (dx.deviceLost || !gfxCmdBufState.prim.device)
        return;
    for (uint32_t i = 0; i < GetSamplerCount(); ++i)
    {
        gfxCmdBufState.samplerTexture[i] = nullptr;
        gfxCmdBufState.prim.device->SetTexture(i, nullptr);
    }
}

// ---- state bits ----

// 0x104BA3AC
static const D3DBLEND s_blendTable[16] = {
    D3DBLEND_ZERO, // "disabled": 0 is only used where there is no blending
    D3DBLEND_ZERO, D3DBLEND_ONE, D3DBLEND_SRCCOLOR, D3DBLEND_INVSRCCOLOR, D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA,
    D3DBLEND_DESTALPHA, D3DBLEND_INVDESTALPHA, D3DBLEND_DESTCOLOR, D3DBLEND_INVDESTCOLOR,
};
// 0x104BA7A0
static const D3DBLENDOP s_blendOpTable[8] = {
    D3DBLENDOP_ADD, D3DBLENDOP_ADD, D3DBLENDOP_SUBTRACT, D3DBLENDOP_REVSUBTRACT, D3DBLENDOP_MIN, D3DBLENDOP_MAX,
};
// 0x1055DAF8
static const D3DCULL s_cullTable[4] = { D3DCULL_NONE, D3DCULL_NONE, D3DCULL_CCW, D3DCULL_CW };
// 0x104BA7B8
static const D3DCMPFUNC s_depthTestTable[4] = { D3DCMP_ALWAYS, D3DCMP_LESS, D3DCMP_EQUAL, D3DCMP_LESSEQUAL };
// 0x104BA7C8
static const D3DSTENCILOP s_stencilOpTable[8] = {
    D3DSTENCILOP_KEEP, D3DSTENCILOP_ZERO, D3DSTENCILOP_REPLACE, D3DSTENCILOP_INCRSAT, D3DSTENCILOP_DECRSAT,
    D3DSTENCILOP_INVERT, D3DSTENCILOP_INCR, D3DSTENCILOP_DECR,
};
// 0x104BA7E8
static const D3DCMPFUNC s_stencilFuncTable[8] = {
    D3DCMP_NEVER, D3DCMP_LESS, D3DCMP_EQUAL, D3DCMP_LESSEQUAL, D3DCMP_GREATER, D3DCMP_NOTEQUAL, D3DCMP_GREATEREQUAL,
    D3DCMP_ALWAYS,
};

static DWORD FloatBits(float value)
{
    DWORD bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// jb_mp_s: 0x10111B60
static void R_HW_EnableAlphaBlend(IDirect3DDevice9 *device, bool wasEnabled, uint32_t changedBits, uint32_t stateBits0)
{
    if (!wasEnabled)
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    if (changedBits & GFXS0_BLENDOP_RGB_MASK)
        device->SetRenderState(D3DRS_BLENDOP, s_blendOpTable[(stateBits0 & GFXS0_BLENDOP_RGB_MASK) >> GFXS0_BLENDOP_RGB_SHIFT]);
    if (changedBits & GFXS0_SRCBLEND_RGB_MASK)
        device->SetRenderState(D3DRS_SRCBLEND, s_blendTable[stateBits0 & GFXS0_SRCBLEND_RGB_MASK]);
    if (changedBits & GFXS0_DSTBLEND_RGB_MASK)
        device->SetRenderState(D3DRS_DESTBLEND, s_blendTable[(stateBits0 & GFXS0_DSTBLEND_RGB_MASK) >> GFXS0_DSTBLEND_RGB_SHIFT]);
    if (changedBits & GFXS0_BLENDOP_ALPHA_MASK)
        device->SetRenderState(D3DRS_BLENDOPALPHA, s_blendOpTable[(stateBits0 & GFXS0_BLENDOP_ALPHA_MASK) >> GFXS0_BLENDOP_ALPHA_SHIFT]);
    if (changedBits & GFXS0_SRCBLEND_ALPHA_MASK)
        device->SetRenderState(D3DRS_SRCBLENDALPHA, s_blendTable[(stateBits0 & GFXS0_SRCBLEND_ALPHA_MASK) >> GFXS0_SRCBLEND_ALPHA_SHIFT]);
    if (changedBits & GFXS0_DSTBLEND_ALPHA_MASK)
        device->SetRenderState(D3DRS_DESTBLENDALPHA, s_blendTable[(stateBits0 & GFXS0_DSTBLEND_ALPHA_MASK) >> GFXS0_DSTBLEND_ALPHA_SHIFT]);
}

// jb_mp_s: 0x10111FD0
static void R_SetAlphaTestFunction(GfxCmdBufState *state, uint32_t stateBits0)
{
    D3DCMPFUNC function = D3DCMP_GREATEREQUAL;
    uint8_t alphaRef = 128;
    if ((stateBits0 & GFXS0_ATEST_MASK) == GFXS0_ATEST_GT_0)
    {
        function = D3DCMP_GREATER;
        alphaRef = 0;
    }
    else if ((stateBits0 & GFXS0_ATEST_MASK) == GFXS0_ATEST_LT_128)
    {
        function = D3DCMP_LESS;
    }
    state->prim.device->SetRenderState(D3DRS_ALPHAFUNC, function);
    if (state->alphaRef != alphaRef)
    {
        state->prim.device->SetRenderState(D3DRS_ALPHAREF, alphaRef);
        state->alphaRef = alphaRef;
    }
}

// The vendors' switches for anti-aliased alpha tests. jb_mp_s: 0x10384D60
void R_HW_SetAlphaAntiAliasingState(IDirect3DDevice9 *device, uint32_t stateBits0)
{
    DWORD format = 0;
    if (!(stateBits0 & (GFXS0_BLENDOP_RGB_MASK | GFXS0_ATEST_DISABLE)))
        format = rdv.r_aaAlpha.current.integer == 2 ? MAKEFOURCC('S', 'S', 'A', 'A') : MAKEFOURCC('A', 'T', 'O', 'C');
    device->SetRenderState(D3DRS_ADAPTIVETESS_Y, format);
}

static DWORD GetColorWrite(uint32_t stateBits0)
{
    return (stateBits0 & GFXS0_COLORWRITE_ALPHA ? D3DCOLORWRITEENABLE_ALPHA : 0)
        | (stateBits0 & GFXS0_COLORWRITE_RGB ? D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE : 0);
}

// jb_mp_s: 0x103854D0
void R_SetState(GfxCmdBufState *state, uint32_t stateBits0)
{
    if (state->refStateBits[0] == stateBits0)
        return;
    IDirect3DDevice9 *device = state->prim.device;
    const uint32_t refStateBits0 = state->refStateBits[0];
    state->refStateBits[0] = stateBits0;
    const uint32_t active = state->activeStateBits[0];
    uint32_t changed = stateBits0 ^ active;
    if (!changed && !((stateBits0 ^ refStateBits0) & (GFXS0_BLENDOP_RGB_MASK | GFXS0_BLENDOP_ALPHA_MASK)))
        return;
    uint32_t bits = stateBits0;
    if (changed & GFXS0_COLORWRITE_MASK)
        device->SetRenderState(D3DRS_COLORWRITEENABLE, GetColorWrite(stateBits0));
    if (changed & GFXS0_ATEST_DISABLE)
        device->SetRenderState(D3DRS_ALPHATESTENABLE, !(stateBits0 & GFXS0_ATEST_DISABLE));
    // What is switched off keeps its settings on the device.
    if (stateBits0 & GFXS0_ATEST_DISABLE)
    {
        bits |= active & GFXS0_ATEST_MASK;
        changed &= ~GFXS0_ATEST_MASK;
    }
    if (changed & GFXS0_ATEST_MASK)
        R_SetAlphaTestFunction(state, stateBits0);
    if (changed & GFXS0_CULL_MASK)
        device->SetRenderState(D3DRS_CULLMODE, s_cullTable[(stateBits0 & GFXS0_CULL_MASK) >> GFXS0_CULL_SHIFT]);
    if (changed & GFXS0_POLYMODE_LINE)
        device->SetRenderState(D3DRS_FILLMODE, stateBits0 & GFXS0_POLYMODE_LINE ? D3DFILL_WIREFRAME : D3DFILL_SOLID);
    const bool wasBlending = (refStateBits0 & GFXS0_BLENDOP_RGB_MASK) != 0;
    if (bits & GFXS0_BLENDOP_RGB_MASK)
    {
        if (!(bits & GFXS0_BLENDOP_ALPHA_MASK))
        {
            bits = (bits & ~GFXS0_BLEND_ALPHA_MASK) | ((bits & GFXS0_BLEND_RGB_MASK) << GFXS0_SRCBLEND_ALPHA_SHIFT);
            changed = (changed & ~GFXS0_BLEND_ALPHA_MASK) | ((active ^ bits) & GFXS0_BLEND_ALPHA_MASK);
        }
        R_HW_EnableAlphaBlend(device, wasBlending, changed, bits);
    }
    else
    {
        constexpr uint32_t blendMask = GFXS0_BLEND_RGB_MASK | GFXS0_BLEND_ALPHA_MASK;
        bits = (bits & ~blendMask) | (active & blendMask);
        changed &= ~blendMask;
        if (wasBlending)
            device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    }
    if (gfxMetrics.hasTransparencyMsaa && rdv.r_aaAlpha.current.integer && (changed & (GFXS0_BLENDOP_RGB_MASK | GFXS0_ATEST_DISABLE)))
        R_HW_SetAlphaAntiAliasingState(device, bits);
    state->activeStateBits[0] = bits;
}

// jb_mp_s: 0x103876D0, 0x10111EE0
static void R_HW_SetPolygonOffset(IDirect3DDevice9 *device, uint32_t stateBits1, uint32_t shadowmapPolygonOffset)
{
    constexpr float biasScale = 1.0f / 65536.0f;
    float scale;
    float bias;
    if ((stateBits1 & GFXS1_POLYGON_OFFSET_MASK) == GFXS1_POLYGON_OFFSET_SHADOWMAP)
    {
        switch (shadowmapPolygonOffset)
        {
        case 0:
            scale = rdv.sm_polygonOffsetScale.current.value;
            bias = rdv.sm_polygonOffsetBias.current.value;
            break;
        case 1:
            scale = rdv.smspot_polygonOffsetScale.current.value;
            bias = rdv.smspot_polygonOffsetBias.current.value;
            break;
        case 2:
            scale = rdv.sm_playerPolygonOffsetScale.current.value;
            bias = rdv.sm_playerPolygonOffsetBias.current.value;
            break;
        default:
            scale = rdv.smspot_playerPolygonOffsetScale.current.value;
            bias = rdv.smspot_playerPolygonOffsetBias.current.value;
            break;
        }
        bias *= biasScale;
    }
    else
    {
        const float level = (float)((stateBits1 & GFXS1_POLYGON_OFFSET_MASK) >> GFXS1_POLYGON_OFFSET_SHIFT);
        scale = level * rdv.r_polygonOffsetScale.current.value;
        bias = rdv.r_polygonOffsetBias.current.value * level * biasScale;
    }
    if (gfxMetrics.slopeScaleDepthBias)
        device->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, FloatBits(scale));
    else
        bias *= 2.0f;
    device->SetRenderState(D3DRS_DEPTHBIAS, FloatBits(bias));
}

// jb_mp_s: 0x10111D80
static void R_HW_SetFrontStencilOps(IDirect3DDevice9 *device, uint32_t stateBits1)
{
    device->SetRenderState(D3DRS_STENCILPASS, s_stencilOpTable[(stateBits1 >> GFXS1_STENCIL_FRONT_PASS_SHIFT) & 7]);
    device->SetRenderState(D3DRS_STENCILFAIL, s_stencilOpTable[(stateBits1 >> GFXS1_STENCIL_FRONT_FAIL_SHIFT) & 7]);
    device->SetRenderState(D3DRS_STENCILZFAIL, s_stencilOpTable[(stateBits1 >> GFXS1_STENCIL_FRONT_ZFAIL_SHIFT) & 7]);
}

// jb_mp_s: 0x10111E00
static void R_HW_SetBackStencilOps(IDirect3DDevice9 *device, uint32_t stateBits1)
{
    device->SetRenderState(D3DRS_CCW_STENCILPASS, s_stencilOpTable[(stateBits1 >> GFXS1_STENCIL_BACK_PASS_SHIFT) & 7]);
    device->SetRenderState(D3DRS_CCW_STENCILFAIL, s_stencilOpTable[(stateBits1 >> GFXS1_STENCIL_BACK_FAIL_SHIFT) & 7]);
    device->SetRenderState(D3DRS_CCW_STENCILZFAIL, s_stencilOpTable[(stateBits1 >> GFXS1_STENCIL_BACK_ZFAIL_SHIFT) & 7]);
}

// Without a back side of its own, the back uses the front's stencil settings.
static uint32_t CopyFrontStencilToBack(uint32_t stateBits1)
{
    constexpr uint32_t shift = GFXS1_STENCIL_BACK_PASS_SHIFT - GFXS1_STENCIL_FRONT_PASS_SHIFT;
    return ((stateBits1 & GFXS1_STENCIL_FRONT_MASK) << shift) | (stateBits1 & 0x000FFFFF);
}

// jb_mp_s: 0x10387A70
void R_SetState1(GfxCmdBufState *state, uint32_t stateBits1)
{
    if (state->refStateBits[1] == stateBits1)
        return;
    state->refStateBits[1] = stateBits1;
    IDirect3DDevice9 *device = state->prim.device;
    const uint32_t active = state->activeStateBits[1];
    uint32_t bits = stateBits1;
    uint32_t changed = bits ^ active;
    if (!changed)
        return;
    if (changed & GFXS1_DEPTHWRITE)
        device->SetRenderState(D3DRS_ZWRITEENABLE, bits & GFXS1_DEPTHWRITE);
    if (changed & GFXS1_DEPTHTEST_DISABLE)
        device->SetRenderState(D3DRS_ZENABLE, !(bits & GFXS1_DEPTHTEST_DISABLE));
    if (bits & GFXS1_DEPTHTEST_DISABLE)
    {
        bits |= active & GFXS1_DEPTHTEST_MASK;
        changed &= ~GFXS1_DEPTHTEST_MASK;
    }
    if (changed & GFXS1_DEPTHTEST_MASK)
        device->SetRenderState(D3DRS_ZFUNC, s_depthTestTable[(bits & GFXS1_DEPTHTEST_MASK) >> GFXS1_DEPTHTEST_SHIFT]);
    if (changed & GFXS1_POLYGON_OFFSET_MASK)
        R_HW_SetPolygonOffset(device, bits, state->shadowmapPolygonOffset);
    if (bits & GFXS1_STENCIL_FRONT_ENABLE)
    {
        if (changed & GFXS1_STENCIL_FRONT_ENABLE)
            device->SetRenderState(D3DRS_STENCILENABLE, TRUE);
    }
    else
    {
        if (changed & GFXS1_STENCIL_FRONT_ENABLE)
            device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
        changed &= 0x7F;
        bits = (bits & 0x7F) | (active & ~0x7Fu);
    }
    if (!(bits & GFXS1_STENCIL_BACK_ENABLE))
    {
        bits = CopyFrontStencilToBack(bits);
        changed = bits ^ active;
    }
    if (changed & GFXS1_STENCIL_FRONT_OPS_MASK)
        R_HW_SetFrontStencilOps(device, bits);
    if (changed & GFXS1_STENCIL_BACK_OPS_MASK)
        R_HW_SetBackStencilOps(device, bits);
    if (changed & GFXS1_STENCIL_FRONT_FUNC_MASK)
        device->SetRenderState(D3DRS_STENCILFUNC, s_stencilFuncTable[(bits & GFXS1_STENCIL_FRONT_FUNC_MASK) >> GFXS1_STENCIL_FRONT_FUNC_SHIFT]);
    if (changed & GFXS1_STENCIL_BACK_FUNC_MASK)
        device->SetRenderState(D3DRS_CCW_STENCILFUNC, s_stencilFuncTable[bits >> GFXS1_STENCIL_BACK_FUNC_SHIFT]);
    state->activeStateBits[1] = bits;
}

// jb_mp_s: 0x10388DD0, 0x103850A0, 0x103853B0
static void R_ForceSetStateBits(IDirect3DDevice9 *device, const uint32_t stateBits[2])
{
    device->SetRenderState(D3DRS_COLORWRITEENABLE, GetColorWrite(stateBits[0]));
    device->SetRenderState(D3DRS_ALPHATESTENABLE, !(stateBits[0] & GFXS0_ATEST_DISABLE));
    device->SetRenderState(D3DRS_CULLMODE, s_cullTable[(stateBits[0] & GFXS0_CULL_MASK) >> GFXS0_CULL_SHIFT]);
    device->SetRenderState(D3DRS_FILLMODE, stateBits[0] & GFXS0_POLYMODE_LINE ? D3DFILL_WIREFRAME : D3DFILL_SOLID);
    if (stateBits[0] & GFXS0_BLENDOP_RGB_MASK)
        R_HW_EnableAlphaBlend(device, false, 0xFFFFFFFF, stateBits[0]);
    else
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);

    const uint32_t bits = stateBits[1];
    device->SetRenderState(D3DRS_ZWRITEENABLE, bits & GFXS1_DEPTHWRITE);
    device->SetRenderState(D3DRS_ZENABLE, !(bits & GFXS1_DEPTHTEST_DISABLE));
    device->SetRenderState(D3DRS_ZFUNC, s_depthTestTable[(bits & GFXS1_DEPTHTEST_MASK) >> GFXS1_DEPTHTEST_SHIFT]);
    R_HW_SetPolygonOffset(device, bits, 0);
    device->SetRenderState(D3DRS_STENCILREF, 0);
    device->SetRenderState(D3DRS_STENCILENABLE, (bits & GFXS1_STENCIL_FRONT_ENABLE) != 0);
    const uint32_t stencil = bits & GFXS1_STENCIL_BACK_ENABLE ? bits : CopyFrontStencilToBack(bits);
    R_HW_SetFrontStencilOps(device, stencil);
    R_HW_SetBackStencilOps(device, stencil);
    device->SetRenderState(D3DRS_STENCILFUNC, s_stencilFuncTable[(stencil & GFXS1_STENCIL_FRONT_FUNC_MASK) >> GFXS1_STENCIL_FRONT_FUNC_SHIFT]);
    device->SetRenderState(D3DRS_CCW_STENCILFUNC, s_stencilFuncTable[stencil >> GFXS1_STENCIL_BACK_FUNC_SHIFT]);
}

// ---- initialization ----

// jb_mp_s: 0x103857D0
void R_InitCmdBufSourceState(GfxCmdBufSourceState *source, const GfxCmdBufInput *input, int32_t cameraView)
{
    *source = {};
    source->input = *input;
    for (int32_t i = 0; i < CONST_SRC_CODE_COUNT; ++i)
    {
        const bool isFilterOrPixelCost = i >= CONST_SRC_CODE_PIXEL_COST_FRACS && i <= CONST_SRC_CODE_FILTER_TAP_7;
        if (s_codeConstUpdateFreq[i] == MTL_UPDATE_RARELY && i >= CONST_SRC_CODE_PIXEL_COST_FRACS && !isFilterOrPixelCost)
        {
            source->constVersions[i] = 1; // comes from the input
        }
        else
        {
            // Must be set before it is used.
            float *value = source->input.consts[i];
            value[0] = value[1] = value[2] = FLT_MAX;
            value[3] = 0.0f;
        }
    }
    source->lightmapIndex = 31;
    source->skinnedPlacement.quat[3] = 1.0f;
    source->skinnedPlacement.scale = 1.0f;
    source->cameraView = cameraView;
    source->renderTarget2D = R_RENDERTARGET_FRAME_BUFFER;
}

// jb_mp_s: 0x10388F90
void R_InitCmdBufState(GfxCmdBufState *state)
{
    GfxCmdBufSourceState *source = state->source;
    IDirect3DDevice9 *device = state->prim.device;
    *state = {};
    state->source = source;
    state->prim.device = device;
    state->activeStateBits[0] = STATE_DEFAULT_0;
    state->activeStateBits[1] = STATE_DEFAULT_1;
    state->refStateBits[0] = STATE_DEFAULT_0;
    state->refStateBits[1] = STATE_DEFAULT_1;
    R_ForceSetStateBits(device, state->activeStateBits);
    device->SetRenderState(D3DRS_ALPHAREF, 0);
    state->alphaRef = 0;
    for (uint32_t i = 0; i < MAX_SAMPLERS; ++i)
        R_HW_InitSamplerState(device, i);
    memset(state->samplerState, SAMPLER_FILTER_NEAREST, sizeof(state->samplerState));
    state->depthRangeType = GFX_DEPTH_RANGE_FULL;
    state->depthRangeNear = 0.0f;
    state->depthRangeFar = 1.0f;
    state->renderTargetId = R_RENDERTARGET_NONE;
    // Not a pointer anything has, so that the first ones are set even if they are null.
    state->prim.vertexDecl = (IDirect3DVertexDeclaration9 *)~(uintptr_t)0;
    state->pixelShader = (const MaterialPixelShader *)~(uintptr_t)0;
    // SUQOS: DEVIATION - the DLL leaves this one null, although the device may still have a shader.
    state->vertexShader = (const MaterialVertexShader *)~(uintptr_t)0;
}

// The constants and images that were set last stay for the next frame. jb_mp_s: 0x103B9460 (its start)
void R_BeginFrameState(const GfxBackEndData *data)
{
    gfxCmdBufInput = gfxCmdBufSourceState.input;
    gfxCmdBufInput.data = data;
    R_InitCmdBufSourceState(&gfxCmdBufSourceState, &gfxCmdBufInput, 0);
    R_InitCmdBufState(&gfxCmdBufState);
}

// jb_mp_s: 0x103AE7F0, 0x10384E30
void R_BeginCmdBufInput()
{
    gfxCmdBufInput = {};
    R_InitCmdBufSourceState(&gfxCmdBufSourceState, &gfxCmdBufInput, 0);
    gfxCmdBufState.source = &gfxCmdBufSourceState;
    gfxCmdBufState.prim.device = dx.device;
    dx.device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, TRUE);
    dx.device->SetRenderState(D3DRS_TWOSIDEDSTENCILMODE, TRUE);
    dx.device->SetRenderState(D3DRS_ZENABLE, FALSE);
    R_InitCmdBufState(&gfxCmdBufState);
    R_SetTextureFilterDvars();
    gfxCmdBufSourceState.sceneViewport = { 0, 0, (int32_t)vidConfig.displayWidth, (int32_t)vidConfig.displayHeight };
    R_SetRenderTargetSize(&gfxCmdBufSourceState, R_RENDERTARGET_FRAME_BUFFER);
    R_SetRenderTarget(&gfxCmdBufState, R_RENDERTARGET_FRAME_BUFFER);
}

// jb_mp_s: 0x103B3560
void RB_InitCodeImages()
{
    const auto set = [](MaterialTextureSource index, uint8_t samplerState, const GfxImage *image, const char *name = nullptr) {
        gfxCmdBufSourceState.input.codeImages[index] = { samplerState, image, name };
    };
    constexpr uint8_t clampLinear = SAMPLER_CLAMP_U | SAMPLER_CLAMP_V | SAMPLER_FILTER_LINEAR;   // 0x62
    constexpr uint8_t clampNearest = SAMPLER_CLAMP_U | SAMPLER_CLAMP_V | SAMPLER_FILTER_NEAREST; // 0x61
    const auto getTargetImage = [](GfxRenderTargetId target) { return gfxRenderTargets[target].image; };

    set(TEXTURE_SRC_CODE_BLACK, SAMPLER_FILTER_NEAREST, rgp.blackImage);
    set(TEXTURE_SRC_CODE_WHITE, SAMPLER_FILTER_NEAREST, rgp.whiteImage);
    set(TEXTURE_SRC_CODE_IDENTITY_NORMAL_MAP, SAMPLER_FILTER_NEAREST, rgp.identityNormalMapImage);
    set(TEXTURE_SRC_CODE_MODEL_LIGHTING, SAMPLER_CLAMP | SAMPLER_FILTER_LINEAR, nullptr);
    set(TEXTURE_SRC_CODE_LIGHTMAP_PRIMARY, clampLinear, nullptr, "lightmapSamplerPrimary");
    set(TEXTURE_SRC_CODE_LIGHTMAP_SECONDARY, clampLinear, nullptr, "lightmapSamplerSecondary");
    set(TEXTURE_SRC_CODE_SHADOWMAP_SUN, gfxMetrics.shadowmapSamplerState, getTargetImage(R_RENDERTARGET_SHADOWMAP_SUN), "shadowmapSamplerSun");
    set(TEXTURE_SRC_CODE_SHADOWMAP_SPOT, gfxMetrics.shadowmapSamplerState, getTargetImage(R_RENDERTARGET_SHADOWMAP_SPOT), "shadowmapSamplerSpot");
    set(TEXTURE_SRC_CODE_SHADOWMAP_PLAYERSUN, gfxMetrics.shadowmapSamplerState, getTargetImage(R_RENDERTARGET_SHADOWMAP_PLAYERSUN), "shadowmapSamplerPlayerSun");
    set(TEXTURE_SRC_CODE_FEEDBACK, clampLinear, nullptr, "feedbackSampler");
    set(TEXTURE_SRC_CODE_RESOLVED_POST_SUN, clampLinear, nullptr);
    set(TEXTURE_SRC_CODE_RESOLVED_SCENE, clampLinear, nullptr);
    set(TEXTURE_SRC_CODE_POST_EFFECT_SRC, clampLinear, getTargetImage(R_RENDERTARGET_POST_EFFECT_SRC), "postEffectSrc");
    set(TEXTURE_SRC_CODE_POST_EFFECT_GODRAYS, clampLinear, getTargetImage(R_RENDERTARGET_POST_EFFECT_GODRAYS), "postEffectGodRays");
    set(TEXTURE_SRC_CODE_POST_EFFECT_0, clampLinear, getTargetImage(R_RENDERTARGET_POST_EFFECT_0), "postEffect0");
    set(TEXTURE_SRC_CODE_POST_EFFECT_1, clampLinear, getTargetImage(R_RENDERTARGET_POST_EFFECT_1), "postEffect1");
    set(TEXTURE_SRC_CODE_SKY, 0, nullptr, "sampler.sky");
    set(TEXTURE_SRC_CODE_LIGHT_ATTENUATION, 0, nullptr, "attenuationSampler");
    set(TEXTURE_SRC_CODE_DYNAMIC_SHADOWS, clampLinear, nullptr);
    set(TEXTURE_SRC_CODE_OUTDOOR, clampLinear, nullptr);
    set(TEXTURE_SRC_CODE_FLOATZ, clampNearest, getTargetImage(R_RENDERTARGET_FLOAT_Z));
    set(TEXTURE_SRC_CODE_STENCIL, clampNearest, getTargetImage(R_RENDERTARGET_STENCIL));
    set(TEXTURE_SRC_CODE_CINEMATIC_Y, clampLinear, nullptr, "cinematicY");
    set(TEXTURE_SRC_CODE_CINEMATIC_CR, clampLinear, nullptr, "cinematicCr");
    set(TEXTURE_SRC_CODE_CINEMATIC_CB, clampLinear, nullptr, "cinematicCb");
    set(TEXTURE_SRC_CODE_CINEMATIC_A, clampLinear, nullptr, "cinematicA");
}

// jb_mp_s: 0x103AE7C0
void RB_InitImages()
{
    RB_InitCodeImages();
    for (uint32_t i = 0; i < MAX_SAMPLERS; ++i)
        R_SetSampler(i, &gfxCmdBufState, SAMPLER_FILTER_NEAREST, rgp.whiteImage);
}

} // namespace qos
