#pragma once

// Impact marks: the pieces of the scene's surfaces that a mark covers.

#include "EffectsCore/fx_marks.h"

namespace qos
{

// For FX_SetMarkFragments. Cuts all triangles inside of the box around a mark that face it.
// jb_mp_s: 0x1036A6A0, 0x1036BE80
void R_MarkFragments(const FxMarkFragments &fragments, FxMarkFragmentsCallback callback, void *callbackContext);

// The marks on the static models and the entities that the camera sees. jb_mp_s: 0x103C7430 (entities)
void R_GenerateMarkVertsForModels();

} // namespace qos
