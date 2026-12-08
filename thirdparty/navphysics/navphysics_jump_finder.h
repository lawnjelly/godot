// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_mesh.h"
#include "navphysics_pointf.h"

namespace NavPhysics {

class JumpFinder {
	struct JumpInfo {
		TVector<u32> to_wall_id;
		//TVector<u32> to_poly_id;
	};

	struct Data {
		Vector<JumpInfo> jump_infos;
		TVector<u32> wall_jump_info;
		void clear() {
			jump_infos.clear();
			wall_jump_info.clear();
		}
	} data;

	void find_wall_jumps(Mesh &r_mesh, u32 p_wall_id);
	bool jump_wall_within_range(const IPoint2 &p_a, const IPoint2 &p_b, const IPoint2 &p_c, const IPoint2 &p_d, freal p_range) const;
	void add_wall_jump(Mesh &r_mesh, u32 p_wall_id_from, u32 p_wall_id_to);
#ifdef JUMP_FINDER_USE_OLD_DROP_POLY_METHOD
	void add_poly_jump(u32 p_wall_id_from, u32 p_poly_id_to);
	bool find_polys_to_jump_down_to(Mesh &r_mesh, u32 p_wall_id, u32 p_poly_id);
#endif
	Mesh::InternalJumpInfo &get_or_create_internal_jump_info(Mesh &r_mesh, u32 p_wall_id) const;
	
	
	// Internal jump records that go up from a poly to a possible internal wall ABOVE them (or in the vicinity).
	// This is to allow jumping onto platforms above a floor, i.e. there are polys ABOVE the current agent floor
	// which can be jumped onto.
	void find_jump_ups(Mesh &r_mesh);
	void prereserve_jump_info(Mesh &r_mesh);

public:
	void find_jumps(Mesh &r_mesh);
};

} //namespace NavPhysics
