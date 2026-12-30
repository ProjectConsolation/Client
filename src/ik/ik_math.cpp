#include "ik_math.h"

#include "cgame/cg_math.h"
#include "xanim/xanim_math.h"

#include <initializer_list>

namespace qos
{

using bg_math::Vec3Copy;

void IK_MatrixFromAxis(const float (*axis)[3], const float *pos, IKMatrix *out)
{
    for (int32_t i = 0; i < 3; ++i)
    {
        Vec3Copy(axis[i], out->m[i]);
        out->m[i][3] = 0.0f;
    }
    Vec3Copy(pos, out->m[3]);
    out->m[3][3] = 1.0f;
}

// jb_mp_s: 0x10329C90
void IK_MatrixFromQuatPos(const float *quat, const float *pos, IKMatrix *out)
{
    const double lengthSq = (double)quat[0] * quat[0] + (double)quat[1] * quat[1] + (double)quat[2] * quat[2]
        + (double)quat[3] * quat[3];
    const double scale = 2.0 / (float)lengthSq;
    const double x = scale * quat[0], y = scale * quat[1], z = scale * quat[2];
    const double xx = x * quat[0], xy = x * quat[1], xz = x * quat[2], xw = x * quat[3];
    const double yy = y * quat[1], yz = y * quat[2], yw = y * quat[3];
    const double zz = z * quat[2], zw = z * quat[3];
    const float axis[3][3] = { { (float)(1.0 - (zz + yy)), (float)(zw + xy), (float)(xz - yw) },
        { (float)(xy - zw), (float)(1.0 - (zz + xx)), (float)(yz + xw) },
        { (float)(yw + xz), (float)(yz - xw), (float)(1.0 - (yy + xx)) } };
    IK_MatrixFromAxis(axis, pos, out);
}

void IK_MatrixGetAxis(const IKMatrix &mat, float (*axis)[3])
{
    for (int32_t i = 0; i < 3; ++i)
        Vec3Copy(mat.m[i], axis[i]);
}

void IK_MatrixSetAxis(const float (*axis)[3], IKMatrix *mat)
{
    for (int32_t i = 0; i < 3; ++i)
        Vec3Copy(axis[i], mat->m[i]);
}

// jb_mp_s: 0x1032D590
void IK_MatrixMultiply(const IKMatrix &first, const IKMatrix &second, IKMatrix *out)
{
    IKMatrix result;
    for (int32_t row = 0; row < 4; ++row)
    {
        for (int32_t column = 0; column < 4; ++column)
        {
            double sum = 0.0;
            for (int32_t i = 0; i < 4; ++i)
                sum += (double)first.m[row][i] * second.m[i][column];
            result.m[row][column] = (float)sum;
        }
    }
    *out = result;
}

// jb_mp_s: 0x10329F20
void IK_MatrixInverse(const IKMatrix &mat, IKMatrix *out)
{
    const float (*const a)[4] = mat.m;
    // The 2x2 determinants of the first and of the last two rows.
    const double s0 = (double)a[0][0] * a[1][1] - (double)a[1][0] * a[0][1];
    const double s1 = (double)a[0][0] * a[1][2] - (double)a[1][0] * a[0][2];
    const double s2 = (double)a[0][0] * a[1][3] - (double)a[1][0] * a[0][3];
    const double s3 = (double)a[0][1] * a[1][2] - (double)a[1][1] * a[0][2];
    const double s4 = (double)a[0][1] * a[1][3] - (double)a[1][1] * a[0][3];
    const double s5 = (double)a[0][2] * a[1][3] - (double)a[1][2] * a[0][3];
    const double c5 = (double)a[2][2] * a[3][3] - (double)a[3][2] * a[2][3];
    const double c4 = (double)a[2][1] * a[3][3] - (double)a[3][1] * a[2][3];
    const double c3 = (double)a[2][1] * a[3][2] - (double)a[3][1] * a[2][2];
    const double c2 = (double)a[2][0] * a[3][3] - (double)a[3][0] * a[2][3];
    const double c1 = (double)a[2][0] * a[3][2] - (double)a[3][0] * a[2][2];
    const double c0 = (double)a[2][0] * a[3][1] - (double)a[3][0] * a[2][1];
    const double determinant = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
    const double inv = determinant != 0.0 ? 1.0 / determinant : 0.0;
    const double result[4][4] = {
        { a[1][1] * c5 - a[1][2] * c4 + a[1][3] * c3, -a[0][1] * c5 + a[0][2] * c4 - a[0][3] * c3,
            a[3][1] * s5 - a[3][2] * s4 + a[3][3] * s3, -a[2][1] * s5 + a[2][2] * s4 - a[2][3] * s3 },
        { -a[1][0] * c5 + a[1][2] * c2 - a[1][3] * c1, a[0][0] * c5 - a[0][2] * c2 + a[0][3] * c1,
            -a[3][0] * s5 + a[3][2] * s2 - a[3][3] * s1, a[2][0] * s5 - a[2][2] * s2 + a[2][3] * s1 },
        { a[1][0] * c4 - a[1][1] * c2 + a[1][3] * c0, -a[0][0] * c4 + a[0][1] * c2 - a[0][3] * c0,
            a[3][0] * s4 - a[3][1] * s2 + a[3][3] * s0, -a[2][0] * s4 + a[2][1] * s2 - a[2][3] * s0 },
        { -a[1][0] * c3 + a[1][1] * c1 - a[1][2] * c0, a[0][0] * c3 - a[0][1] * c1 + a[0][2] * c0,
            -a[3][0] * s3 + a[3][1] * s1 - a[3][2] * s0, a[2][0] * s3 - a[2][1] * s1 + a[2][2] * s0 },
    };
    for (int32_t row = 0; row < 4; ++row)
        for (int32_t column = 0; column < 4; ++column)
            out->m[row][column] = (float)(result[row][column] * inv);
}

// jb_mp_s: 0x1032DA80
void IK_CalcLocalMatrix(const IKMatrix &child, const IKMatrix &parent, IKMatrix *out)
{
    IKMatrix inverse;
    IK_MatrixInverse(parent, &inverse);
    IK_MatrixMultiply(child, inverse, out);
}

// jb_mp_s: 0x1026AA70
static void IK_QuatSlerp(const float *from, const float *to, float fraction, float *out)
{
    double dot = 0.0;
    for (int32_t i = 0; i < 4; ++i)
        dot += (double)from[i] * to[i];
    const double sign = dot < 0.0 ? -1.0 : 1.0;
    dot *= sign;
    double fromScale = 1.0 - fraction;
    double toScale = fraction;
    if (dot <= 0.9900000095367432)
    {
        const double angle = std::acos(dot);
        const double sine = std::sin(angle);
        fromScale = std::sin((1.0 - fraction) * angle) / sine;
        toScale = std::sin(angle * fraction) / sine;
    }
    for (int32_t i = 0; i < 4; ++i)
        out[i] = (float)(to[i] * toScale * sign + from[i] * fromScale);
}

// jb_mp_s: 0x1032B860
void IK_MatrixLerp(const IKMatrix &from, const IKMatrix &to, float fraction, IKMatrix *out)
{
    float axis[3][3], fromQuat[4], toQuat[4], quat[4], pos[3];
    IK_MatrixGetAxis(from, axis);
    anim_math::AxisToQuat(axis, fromQuat);
    IK_MatrixGetAxis(to, axis);
    anim_math::AxisToQuat(axis, toQuat);
    IK_QuatSlerp(fromQuat, toQuat, fraction, quat);
    bg_math::Vec3Lerp(from.m[3], to.m[3], fraction, pos);
    IK_MatrixFromQuatPos(quat, pos, out);
}

void IK_MatrixRotate(const float (*axis)[3], IKMatrix *mat)
{
    float rotated[3][3];
    for (int32_t row = 0; row < 3; ++row)
    {
        for (int32_t column = 0; column < 3; ++column)
        {
            rotated[row][column] = (float)((double)mat->m[row][0] * axis[0][column]
                + (double)mat->m[row][1] * axis[1][column] + (double)mat->m[row][2] * axis[2][column]);
        }
        }
    for (int32_t row = 0; row < 3; ++row)
    {
        Vec3Copy(rotated[row], mat->m[row]);
        mat->m[row][3] = 0.0f;
    }
}

static void IK_NegateRow(IKMatrix *mat, int32_t row)
{
    for (int32_t i = 0; i < 3; ++i)
        mat->m[row][i] = -mat->m[row][i];
}

// jb_mp_s: 0x10329C30
void IK_FlipHack(IKMatrix *mat)
{
    IK_NegateRow(mat, 0);
    IK_NegateRow(mat, 2);
}

float IK_Clamp01(double value)
{
    const float rounded = (float)value;
    return rounded < 0.0f ? 0.0f : (rounded < 1.0f ? rounded : 1.0f);
}

struct IKLimbAngles
{
    float dir[3]; // from the first joint to the target
    float upperSin, upperCos;
    float lowerSin, lowerCos;
};

// The angles of both bones against the line to the target. jb_mp_s: 0x1032F240
static void IK_CalcLimbAngles(const float *target, const float *start, const IKJointVars &joints, IKLimbAngles *out)
{
    float delta[3];
    bg_math::Vec3Sub(target, start, delta);
    const float distance = bg_math::Vec3Length(delta);
    const double inv = 1.0 / distance;
    for (int32_t i = 0; i < 3; ++i)
        out->dir[i] = (float)(delta[i] * inv);
    const auto clamp = [](double value) { return bg_math::ClampFloat((float)value, -1.0f, 1.0f); };
    out->upperCos = clamp(distance * (double)joints.upperInv + inv * joints.upperDiff);
    out->lowerCos = clamp(distance * (double)joints.lowerInv + inv * joints.lowerDiff);
    out->upperSin = (float)std::sqrt(1.0 - (double)out->upperCos * out->upperCos);
    out->lowerSin = (float)std::sqrt(1.0 - (double)out->lowerCos * out->lowerCos);
}

// normal: of the plane in which the limb was bent; twist turns that plane about the line to the target.
// jb_mp_s: 0x1032E680
static void IK_BuildLimb(const float *normal, const IKLimbAngles &angles, float upperLength, const float *start,
    float twistSin, float twistCos, IKMatrix *upper, IKMatrix *lower)
{
    const float *const d = angles.dir;
    float u[3], w[3];
    bg_math::Vec3Cross(d, normal, u);
    if (bg_math::Vec3Normalize(u) < 0.0099999998f)
        bg_math::Vec3Set(u, 0.0f, 0.0f, 1.0f);
    bg_math::Vec3Cross(u, d, w);
    const auto combine = [&](double along, double side, double up, float *row) {
        for (int32_t i = 0; i < 3; ++i)
            row[i] = (float)(side * w[i] + along * d[i] + up * u[i]);
    };
    float axis[3][3];
    combine(angles.upperCos, (double)angles.upperSin * twistCos, (double)angles.upperSin * twistSin, axis[0]);
    combine(-angles.upperSin, (double)angles.upperCos * twistCos, (double)angles.upperCos * twistSin, axis[1]);
    combine(0.0, -twistSin, twistCos, axis[2]);
    IK_MatrixFromAxis(axis, start, upper);
    float middle[3];
    bg_math::Vec3Mad(start, upperLength, axis[0], middle);
    combine(angles.lowerCos, -(double)angles.lowerSin * twistCos, -(double)angles.lowerSin * twistSin, axis[0]);
    combine(angles.lowerSin, (double)angles.lowerCos * twistCos, (double)angles.lowerCos * twistSin, axis[1]);
    IK_MatrixFromAxis(axis, middle, lower);
}

// The limb bones of the model bend about their z axis the other way round: y, z -> z, -y and back.
static void IK_ToLimbAxis(IKMatrix *mat)
{
    float y[3];
    Vec3Copy(mat->m[1], y);
    Vec3Copy(mat->m[2], mat->m[1]);
    bg_math::Vec3Scale(y, -1.0f, mat->m[2]);
}

static void IK_FromLimbAxis(IKMatrix *mat)
{
    float y[3];
    Vec3Copy(mat->m[1], y);
    bg_math::Vec3Scale(mat->m[2], -1.0f, mat->m[1]);
    Vec3Copy(y, mat->m[2]);
}

static void IK_ClampReach(const IKJointVars &joints, const float *start, float *target)
{
    float delta[3];
    bg_math::Vec3Sub(target, start, delta);
    const float distance = bg_math::Vec3Normalize(delta);
    const float reach = (float)((double)joints.lowerLength + joints.upperLength);
    if (distance > reach)
        bg_math::Vec3Mad(start, reach, delta, target);
}

static void IK_SolveLimb(const IKJointVars &joints, float *target, const IKMatrix &upperNow, float twistSin,
    float twistCos, IKMatrix *upper, IKMatrix *lower)
{
    const float *const start = upperNow.m[3];
    IKLimbAngles angles;
    IK_CalcLimbAngles(target, start, joints, &angles);
    float normal[3];
    bg_math::Vec3Cross(upperNow.m[2], angles.dir, normal);
    IK_BuildLimb(normal, angles, joints.upperLength, start, twistSin, twistCos, upper, lower);
    IK_FromLimbAxis(upper);
    IK_FromLimbAxis(lower);
}

// jb_mp_s: 0x1032F430
void IK_SolveArm(const IKState *ik, const IKJointVars &joints, bool leftSide, float *target, const IKMatrix &upperNow,
    IKMatrix *upper, IKMatrix *lower)
{
    IKMatrix now = upperNow;
    if (leftSide)
    {
        IK_NegateRow(&now, 1);
        IK_NegateRow(&now, 2);
    }
    IK_ToLimbAxis(&now);
    IK_ClampReach(joints, now.m[3], target);

    // On a pipe and a ladder the elbows go out with the height of the hands.
    double angle = 0.0;
    if (ik->layers[IKLAYER_PIPE].lerp != 0.0f)
        angle = IK_Clamp01(((double)target[2] - 60.0) / (80.0 - 60.0)) * 30.0;
    else if (ik->layers[IKLAYER_LADDER].lerp != 0.0f)
        angle = IK_Clamp01(((double)target[2] - 60.0) / (80.0 - 60.0)) * 70.0;
    const float radians = (float)(angle * bg_math::DEG_TO_RAD);
    IK_SolveLimb(joints, target, now, (float)std::sin((double)radians), (float)std::cos((double)radians), upper, lower);
    if (leftSide)
    {
        for (IKMatrix *const mat : std::initializer_list<IKMatrix *>{ upper, lower })
        {
            IK_NegateRow(mat, 1);
            IK_NegateRow(mat, 2);
        }
    }
}

// jb_mp_s: 0x1032FBE0
void IK_SolveLeg(const IKJointVars &joints, bool rightSide, float *target, const IKMatrix &upperNow, IKMatrix *upper,
    IKMatrix *lower)
{
    IKMatrix now = upperNow;
    if (rightSide)
        IK_FlipHack(&now);
    IK_ToLimbAxis(&now);
    IK_ClampReach(joints, now.m[3], target);
    IK_SolveLimb(joints, target, now, 0.0f, 1.0f, upper, lower);
    if (rightSide)
    {
        IK_FlipHack(upper);
        IK_FlipHack(lower);
    }
}

} // namespace qos
