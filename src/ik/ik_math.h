#pragma once

// Matrices and the two-bone solution of the limbs. Sums are made in double and rounded when stored, like the DLL.

#include "ik.h"

#include <cmath>
#include <cstring>

namespace qos
{

inline constexpr IKMatrix ikIdentity = { { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f },
    { 0.0f, 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f } } };

// The three rows of axis and the position.
void IK_MatrixFromAxis(const float (*axis)[3], const float *pos, IKMatrix *out);
void IK_MatrixFromQuatPos(const float *quat, const float *pos, IKMatrix *out);
void IK_MatrixGetAxis(const IKMatrix &mat, float (*axis)[3]);
// Leaves the position.
void IK_MatrixSetAxis(const float (*axis)[3], IKMatrix *mat);
// first, then second. out may be one of them.
void IK_MatrixMultiply(const IKMatrix &first, const IKMatrix &second, IKMatrix *out);
void IK_MatrixInverse(const IKMatrix &mat, IKMatrix *out);
// child seen from parent; both are in the same space. out may be one of them.
void IK_CalcLocalMatrix(const IKMatrix &child, const IKMatrix &parent, IKMatrix *out);
void IK_MatrixLerp(const IKMatrix &from, const IKMatrix &to, float fraction, IKMatrix *out);
// Turns by axis before mat; the position stays.
void IK_MatrixRotate(const float (*axis)[3], IKMatrix *mat);

// The bones of the left side point the other way.
void IK_FlipHack(IKMatrix *mat);

float IK_Clamp01(double value);
inline float IK_Pow(double base, double exponent)
{
    return (float)std::pow((double)(float)base, (double)(float)exponent);
}

// The two bones of a limb whose end is at target, which is moved in when it is out of reach. upper and lower come in
// as they are now in the space of the entity and hold the result.
void IK_SolveArm(const IKState *ik, const IKJointVars &joints, bool leftSide, float *target, const IKMatrix &upperNow,
    IKMatrix *upper, IKMatrix *lower);
void IK_SolveLeg(const IKJointVars &joints, bool rightSide, float *target, const IKMatrix &upperNow, IKMatrix *upper,
    IKMatrix *lower);

} // namespace qos
