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
	static String poly(const Mesh &p_mesh, u32 p_poly_id, bool p_ceiling = false);
	static String agent(const Agent &p_agent);
	static String agent_2D(const Agent &p_agent);
	static String str(const IPoint3 &p_pt, const char * p_prefix = nullptr);
	static String str(const IPoint2 &p_pt, const char * p_prefix = nullptr);
};

} // namespace
