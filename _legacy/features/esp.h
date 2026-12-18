#pragma once
#include "core/types.h"

struct ImDrawList;
void RenderESP(ImDrawList* dl, const ViewMatrix& vm, float w, float h, const Vec3& localOrigin);