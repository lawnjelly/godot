// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_defines.h"

namespace NavPhysics {

class Mesh;
struct IPoint3;
struct IPoint2;

class Debug
{
public:
	static String wall(const Mesh &p_mesh, u32 p_wall_id);
	static String poly(const Mesh &p_mesh, u32 p_poly_id, bool p_ceiling = false);
	static String agent(const Agent &p_agent);
	static String agent_2D(const Agent &p_agent);
	static String str(const IPoint3 &p_pt, const char * p_prefix = nullptr, i32 p_divisor = 100);
	static String str(const IPoint2 &p_pt, const char * p_prefix = nullptr, i32 p_divisor = 100);
};

} // namespace
