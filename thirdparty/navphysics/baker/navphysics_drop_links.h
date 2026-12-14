// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_baker.h"

namespace NavPhysics {

class DropLinks {
	static bool _find_physical_ledge(const Baker &p_baker, u32 p_span_idx, u32 p_x, u32 p_z, int p_cw_dir,
			u32 &r_edge_idx, int &r_ex, int &r_ez);

public:
	static bool is_jump_down_edge(const Baker &p_baker, u32 p_span_idx, u32 p_x, u32 p_z, int p_cw_dir, i32 p_min_jump_dy = 0);

	static void collect_edge_probes(const Baker &p_baker, u32 p_span_idx, u32 p_x, u32 p_z, int p_cw_dir,
			i32 p_tile_origin_x, i32 p_tile_origin_z, i32 p_min_jump_dy,
			Vector<Baker::DropProbe> &r_probes);

	static void resolve_drop_polys(const Baker &p_baker, const Vector<Baker::DropProbe> &p_probes,
			i32 p_min_jump_dy, Baker::NavMeshData &r_mesh);
};

} // namespace NavPhysics
