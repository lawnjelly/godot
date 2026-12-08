// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_baker.h"

namespace NavPhysics {

class JumpLinks {
	static bool _is_column_blocked(const Baker &p_baker, i32 p_vx, i32 p_vz, i64 p_body_min, i64 p_body_max);
	static bool _is_start_overhang_blocked(const Baker &p_baker, i32 p_vx, i32 p_vz, i64 p_floor_y, i64 p_floor_tol, i64 p_head_y);
	
public:
	static bool is_corridor_clear(const Baker &p_baker, const IPoint3 &p_from, const IPoint3 &p_to);
	
	static void resolve_jump_links(const Baker &p_baker, const Baker::IntParameters &p_ip,
			i32 p_min_jump_dy, Baker::NavMeshData &r_mesh);
};

} // namespace NavPhysics
