// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_defines.h"

namespace NavPhysics {

class Mesh;

class Debug
{
public:
	static String poly(const Mesh &p_mesh, u32 p_poly_id, bool p_ceiling = false);
};

} // namespace
