#include "cm_local.h"

#include <cmath>

namespace qos
{

// jb_mp_s: 0x10421490
void CM_AnglesToAxis(const float *angles, float axis[3][3])
{
    constexpr double DEG_TO_RAD = 0.01745329238474369;
    const float yaw = (float)(angles[1] * DEG_TO_RAD);
    const float pitch = (float)(angles[0] * DEG_TO_RAD);
    const float roll = (float)(angles[2] * DEG_TO_RAD);
    const double cy = (float)cos(yaw);
    const double sy = (float)sin(yaw);
    const double cp = (float)cos(pitch);
    const double sp = (float)sin(pitch);
    const double cr = (float)cos(roll);
    const double sr = (float)sin(roll);
    axis[0][0] = (float)(cp * cy);
    axis[0][1] = (float)(cp * sy);
    axis[0][2] = (float)-sp;
    axis[1][0] = (float)(cy * (sr * sp) - cr * sy);
    axis[1][1] = (float)(cr * cy + sy * (sr * sp));
    axis[1][2] = (float)(sr * cp);
    axis[2][0] = (float)(cy * (cr * sp) + sy * sr);
    axis[2][1] = (float)(sy * (cr * sp) - sr * cy);
    axis[2][2] = (float)(cr * cp);
}

// jb_mp_s: 0x103E25B0
int32_t CM_PointLeafnum(const float *point)
{
    int32_t num = 0;
    do
    {
        const cNode_t &node = cm->nodes[num];
        const cplane_s &plane = *node.plane;
        const float distance = plane.type < 3 ? point[plane.type] : CM_Dot(plane.normal, point);
        num = node.children[distance - plane.dist >= 0.0f ? 0 : 1];
    } while (num >= 0);
    return -1 - num;
}

// 1: in front, 2: behind, 3: both.
// jb_mp_s: 0x10266D10
static int32_t BoxOnPlaneSide(const float *mins, const float *maxs, const cplane_s *plane)
{
    float nearCorner[3];
    float farCorner[3];
    for (int32_t i = 0; i < 3; ++i)
    {
        const bool negative = (plane->signbits >> i) & 1;
        farCorner[i] = negative ? mins[i] : maxs[i];
        nearCorner[i] = negative ? maxs[i] : mins[i];
    }
    int32_t sides = 0;
    if (CM_Dot(plane->normal, farCorner) >= plane->dist)
        sides = 1;
    if (CM_Dot(plane->normal, nearCorner) < plane->dist)
        sides |= 2;
    return sides;
}

// jb_mp_s: 0x103E2510
void CM_BoxLeafnums_r(leafList_t *ll, int32_t nodenum)
{
    while (nodenum >= 0)
    {
        const cNode_t &node = cm->nodes[nodenum];
        const int32_t side = BoxOnPlaneSide(ll->bounds[0], ll->bounds[1], node.plane);
        if (side == 1)
        {
            nodenum = node.children[0];
        }
        else
        {
            if (side != 2)
                CM_BoxLeafnums_r(ll, node.children[0]);
            nodenum = node.children[1];
        }
    }
    const int32_t leafnum = -1 - nodenum;
    if (cm->leafs[leafnum].cluster != -1)
        ll->lastLeaf = leafnum;
    if (ll->count < ll->maxcount)
        ll->list[ll->count++] = (uint16_t)leafnum;
    else
        ll->overflowed = true;
}

// jb_mp_s: 0x103E2660
int32_t CM_BoxLeafnums(const float *mins, const float *maxs, uint16_t *list, int32_t listsize, int32_t *lastLeaf)
{
    leafList_t ll{};
    ll.maxcount = listsize;
    ll.list = list;
    CM_Copy(mins, ll.bounds[0]);
    CM_Copy(maxs, ll.bounds[1]);
    CM_BoxLeafnums_r(&ll, 0);
    *lastLeaf = ll.lastLeaf;
    return ll.count;
}

static bool CM_IsPointInBrush(const float *point, const cbrush_t &brush)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        if (brush.mins[i] > point[i] || point[i] > brush.maxs[i])
            return false;
    }
    for (uint32_t i = 0; i < brush.numsides; ++i)
    {
        const cplane_s &plane = *brush.sides[i].plane;
        if (CM_Dot(plane.normal, point) > plane.dist)
            return false;
    }
    return true;
}

// jb_mp_s: 0x103E2390
static uint32_t CM_PointContentsLeafBrushNode_r(const float *point, const cLeafBrushNode_t *node)
{
    uint32_t contents = 0;
    while (node->leafBrushCount <= 0)
    {
        if (node->leafBrushCount)
            contents |= CM_PointContentsLeafBrushNode_r(point, node + 1);
        const cLeafBrushNodeChildren_t &children = node->data.children;
        node += children.childOffset[children.dist < point[node->axis] ? 0 : 1];
    }
    for (int32_t i = 0; i < node->leafBrushCount; ++i)
    {
        const cbrush_t &brush = cm->brushes[node->data.leaf.brushes[i]];
        if (CM_IsPointInBrush(point, brush))
            contents |= (uint32_t)brush.contents;
    }
    return contents;
}

// The IDB calls it BG_GetSurfaceTypeData.
// jb_mp_s: 0x103E26F0
uint32_t CM_PointContents(const float *point, uint32_t model)
{
    const cLeaf_t *leaf = model ? &CM_ClipHandleToModel(model)->leaf : &cm->leafs[CM_PointLeafnum(point)];
    if (!leaf->leafBrushNode)
        return 0;
    for (int32_t i = 0; i < 3; ++i)
    {
        if (leaf->mins[i] >= point[i] || point[i] >= leaf->maxs[i])
            return 0;
    }
    return CM_PointContentsLeafBrushNode_r(point, &cm->leafbrushNodes[leaf->leafBrushNode]);
}

// jb_mp_s: 0x103E2790
uint32_t CM_TransformedPointContents(const float *point, uint32_t model, const float *origin, const float *angles)
{
    float local[3];
    CM_Sub(point, origin, local);
    if (angles[0] != 0.0f || angles[1] != 0.0f || angles[2] != 0.0f)
    {
        float axis[3][3];
        CM_AnglesToAxis(angles, axis);
        CM_Rotate(local, axis, local);
    }
    return CM_PointContents(local, model);
}

// jb_mp_s: 0x103E2330
const uint8_t *CM_ClusterPVS(int32_t cluster)
{
    if (!cm->vised)
        return cm->visibility;
    return cm->visibility + (ptrdiff_t)cluster * cm->clusterBytes;
}

// jb_mp_s: 0x103E2920
bool CM_IsEdgeWalkable(int32_t triIndex, int32_t edgeIndex)
{
    const int32_t bit = 3 * triIndex + edgeIndex;
    return (cm->triEdgeIsWalkable[bit >> 3] >> (bit & 7)) & 1;
}

} // namespace qos
