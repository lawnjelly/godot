// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#include "navphysics_jump_finder.h"
#include "navphysics_mesh_funcs.h"

//#define JUMP_FINDER_USE_OLD_DROP_POLY_METHOD

namespace NavPhysics {

Mesh::EdgeJumpInfo &JumpFinder::get_or_create_internal_jump_info(Mesh &r_mesh, u32 p_wall_id) const {
	Wall &wall = r_mesh._walls[p_wall_id];

	if (wall.jump_info_id == UINT32_MAX) {
		wall.jump_info_id = r_mesh.jump_data.edge_jump_info.size();
		r_mesh.jump_data.edge_jump_info.request();
	}

	return r_mesh.jump_data.edge_jump_info[wall.jump_info_id];
}


bool JumpFinder::jump_wall_within_range(const IPoint2 &p_a, const IPoint2 &p_b, const IPoint2 &p_c, const IPoint2 &p_d, freal p_range) const {
	// Bandit the float routine, this doesn't need to be super accurate anyway.
	MeshFuncs funcs;
	freal dist = funcs.get_closest_distance_between_segments(p_a, p_b, p_c, p_d);

	return dist <= p_range;
}

#ifdef JUMP_FINDER_USE_OLD_DROP_POLY_METHOD
void JumpFinder::add_poly_jump(u32 p_wall_id_from, u32 p_poly_id_to) {
	// If the wall from doesn't yet have a jump_info, create one.
	if (data.wall_jump_info[p_wall_id_from] == UINT32_MAX) {
		data.wall_jump_info[p_wall_id_from] = data.jump_infos.size();
		data.jump_infos.resize(data.jump_infos.size() + 1);
	}

	// Get the relevant jump info.
	u32 jump_info_id = data.wall_jump_info[p_wall_id_from];
	JumpInfo &jump_info = data.jump_infos[jump_info_id];

	// Add the poly we can jump down to.
	if (jump_info.to_poly_id.find(p_poly_id_to) == -1) {
		jump_info.to_poly_id.push_back(p_poly_id_to);
#ifdef NP_DEBUG_JUMPFINDER
		log(String("Adding jump poly from wall ") + p_wall_id_from + " to poly " + p_poly_id_to);
#endif
	}
}

// Returns true if we can jump directly down to this poly, and it was registered.
bool JumpFinder::find_polys_to_jump_down_to(Mesh &r_mesh, u32 p_wall_id, u32 p_poly_id) {
	const Wall &wall = r_mesh.get_wall(p_wall_id);

	// Don't check a wall against the poly it is coming from.
	if (wall.poly_id == p_poly_id) {
		return false;
	}

	// Basically we need a line segment poly test.
	// We can test whether either of the wall points are inside the poly.
	// If not we should still intersect the wall with each poly wall, if there is a hit,
	// then we add the poly to the jump list.
	IPoint3 a, b;
	r_mesh.get_wall_verts3(p_wall_id, a, b);
	IPoint2 a2 = a.xz();
	IPoint2 b2 = b.xz();

	// If the points of the wall are BELOW the poly AABB, reject, as poly jumps are for jumping down only.
	const IRect3 &poly_bound = r_mesh.get_poly_bound(p_poly_id);
	i32 poly_bound_top = poly_bound.position.y + poly_bound.size.y;
	if (a.y <= poly_bound_top || b.y <= poly_bound_top) {
		return false;
	}

	// Don't consider any polys which are linked to the wall by one of the two wall verts.
	if (r_mesh.poly_contains_vert(p_poly_id, wall.vert_a)) {
		return false;
	}
	if (r_mesh.poly_contains_vert(p_poly_id, wall.vert_b)) {
		return false;
	}

	bool within = false;

	within = r_mesh.poly_contains_point(p_poly_id, a.xz()) || r_mesh.poly_contains_point(p_poly_id, b.xz());

	if (!within) {
		const Poly &poly = r_mesh.get_poly(p_poly_id);

		for (u32 w = 0; w < poly.num_inds; w++) {
			u32 poly_wall_id = poly.first_ind + w;
			IPoint2 pt_hit;
			if (r_mesh.wall_segments_find_intersect(poly_wall_id, a2, b2, pt_hit)) {
				within = true;
				break;
			}
		}
	}

	if (within) {
#ifdef NP_DEBUG_JUMPFINDER
		// log(String("Wall ") + a + " to " + b + " is within");
		// r_mesh.debug_poly(p_poly_id);
#endif
		add_poly_jump(p_wall_id, p_poly_id);
	}

	return within;
}

#endif

void JumpFinder::add_wall_jump(Mesh &r_mesh, u32 p_wall_id_from, u32 p_wall_id_to) {
	// First ensure that both polys are marked for internal connection.
	// IS THIS NECESSARY?
	/*
	if (r_mesh.is_link_hard(p_wall_id_from)) {
		r_mesh._links[p_wall_id_from] |= (u32) LinkFlags::LINK_FLAG_INTERNAL_JUMP_UP;
	}

	if (r_mesh.is_link_hard(p_wall_id_to)) {
		r_mesh._links[p_wall_id_to] |= (u32) LinkFlags::LINK_FLAG_INTERNAL_JUMP_UP;
	}
	*/
	////////////////////////////

	// If there is no jump info for this wall, create one.
	if (data.wall_jump_info[p_wall_id_from] == UINT32_MAX) {
		data.wall_jump_info[p_wall_id_from] = data.jump_infos.size();
		data.jump_infos.resize(data.jump_infos.size() + 1);
	}

	// Get the relevant jump info for this wall.
	u32 jump_info_id = data.wall_jump_info[p_wall_id_from];
	JumpInfo &jump_info = data.jump_infos[jump_info_id];

	// Add the jump TO if it isn't already present.
	jump_info.to_wall_id.check_and_push_back(p_wall_id_to);
}

void JumpFinder::find_wall_jumps(Mesh &r_mesh, u32 p_wall_id) {
	const Wall &source_wall = r_mesh.get_wall(p_wall_id);

	// Scan out in the direction of the normal for any other suitable polys within range.

	const freal range = r_mesh.extension_data.agent_radius * 4;

	IPoint3 a3, b3;
	a3 = r_mesh.get_vert(source_wall.get_swapped_vert_a());
	b3 = r_mesh.get_vert(source_wall.get_swapped_vert_b());

	IPoint2 a, b;
	a = a3.xz();
	b = b3.xz();

	IPoint2 wall_vec = b - a;

	IPoint2 c = a;
	IPoint2 d = b;

	IPoint2 vec = -source_wall.normal;
	vec.normalize_to_scale(range);

	c += vec;
	d += vec;

	// Bounding box that is around the wall, extending in the direction of the normal by "range".
	IRect2 rect;
	rect.position = a;
	rect.expand_to_fast(b);
	rect.expand_to_fast(c);
	rect.expand_to_fast(d);
	rect.increment_size();

	// Very rough, will overestimate the polys within range.
	Vector<XZFinder::CellResult> results;
	r_mesh.floor.poly_finder.find_cells(rect, results);

//#define NAVPHYSICS_JUMPFINDER_EXPORT_SVG
#ifdef NAVPHYSICS_JUMPFINDER_EXPORT_SVG
	Vector<u32> export_walls;
	export_walls.push_back(p_wall_id);
	Vector<u32> export_polys;
#endif

	// This is just to differentiate between internal and external, both of which
	// call this same routine.
	bool is_internal = r_mesh.is_link_internal_up_or_down(p_wall_id);

	// N.B. make sure these are signed for signed comparisons below, to prevent overflow.
	i32 max_drop = r_mesh.extension_data.agent_max_drop;
	i32 max_jump = r_mesh.extension_data.agent_max_jump;

	i32 from_highest = MAX(a3.y, b3.y);
	i32 from_lowest = MIN(a3.y, b3.y);

	// Find all polys within range of the wall,
	// and all walls within range facing the source wall.
	for (u32 r = 0; r < results.size(); r++) {
		const XZFinder::CellResult &cr = results[r];

		for (u32 p = 0; p < cr.num_ids; p++) {
			u32 poly_id = cr.ids[p];

			// We can jump internally via two methods:
			// * down directly inside a poly
			// * across a gap to an edge

			// Look for polys we can jump DOWN to.
#ifdef JUMP_FINDER_USE_OLD_DROP_POLY_METHOD
			if (is_internal && find_polys_to_jump_down_to(r_mesh, p_wall_id, poly_id)) {
				// Done, we can jump down directly to the poly, no need to check walls individually.
			} else {
#endif
				if (is_internal) {
					const Poly &poly = r_mesh.get_poly(poly_id);

					for (u32 w = 0; w < poly.num_inds; w++) {
						u32 wid = poly.first_ind + w;

						// Is the wall marked as internal?
						if (!r_mesh.is_link_internal(wid)) {
							continue;
						}

						const Wall &wall = r_mesh.get_wall(wid);

						// Normals?
						float dot = source_wall.normal.dot_normalized(wall.normal);
						if (dot < 0) {
							IPoint3 j3, k3;
							r_mesh.get_wall_verts3(wid, j3, k3);

							i32 to_lowest = MIN(j3.y, k3.y);
							i32 to_highest = MAX(j3.y, k3.y);

							// Don't want to register jumps up here.
							if (to_lowest > from_highest) {
								continue;
							}

							i32 drop = from_lowest - to_highest;
							if (max_drop) {
								if (drop > max_drop) {
									continue;
								}
							}

							IPoint2 j, k;
							j = j3.xz();
							k = k3.xz();

							// Both points must be ahead of the source wall.
							i64 cross = wall_vec.cross(j - a);

							if (cross > 0) {
								continue;
							}

							cross = wall_vec.cross(k - a);
							if (cross > 0) {
								continue;
							}

							// HEIGHT CHECKS!
							// NYI. This will make runtime more efficient,
							// especially in levels with multiple floors.

							if (jump_wall_within_range(a, b, j, k, range)) {
								// Add the jump wall (to both).
								// log(String("\t") + p_wall_id + " adding jump wall " + j + " -> " + k);
								add_wall_jump(r_mesh, p_wall_id, wid);

								// We are marking from the edges DOWN.
								// Only add the reciprocal IF it is within the max jump height (i.e. that we can jump the other way).
								if (drop <= max_jump) {
									add_wall_jump(r_mesh, wid, p_wall_id);
								}
							}
						}
					} // for w
				} // If we couldn't jump down to poly directly.
			} // for p
		} // for r

#ifdef NAVPHYSICS_JUMPFINDER_EXPORT_SVG
		u32 jump_info_id = data.wall_jump_info[p_wall_id];
		if (jump_info_id != UINT32_MAX) {
			const JumpInfo &ji = data.jump_infos[jump_info_id];

#if 0
		if (ji.to_poly_id.size())
		{
			for (u32 n=0; n<ji.to_poly_id.size(); n++)
			{
				export_polys.push_back(ji.to_poly_id[n]);
			}
			
			r_mesh.svg_export_custom(String("../jump_wall_") + p_wall_id + ".svg", export_walls, export_polys);
		}
#else
			if (ji.to_wall_id.size()) {
				for (u32 n = 0; n < ji.to_wall_id.size(); n++) {
					u32 wall_id = ji.to_wall_id[n];
					const Wall &wall = r_mesh.get_wall(wall_id);
					if (wall.poly_id != UINT32_MAX) {
						if (export_polys.find(wall.poly_id) == -1) {
							export_polys.push_back(wall.poly_id);
						}
					}
				}
				if (export_polys.size() > 1) {
					log(String("lots of export polys") + export_polys.size());
					r_mesh.svg_export_custom(String("../jump_wall_wall_") + p_wall_id + ".svg", export_walls, export_polys);
				}
			}
#endif
		}
#endif
	}

	void JumpFinder::find_jump_ups(Mesh & r_mesh) {
		// First blank out all the jump ups for each polys.
		for (u32 n = 0; n < r_mesh.get_num_polys(); n++) {
			PolyExtra &ex = r_mesh.get_poly_extra(n);
			ex.jump_up_id = UINT32_MAX;
		}

		// First pre-construct a list of internal walls that will be used to collide check against each poly.
		Vector<u32> jump_wall_ids;
		Vector<IRect3> jump_wall_bounds;

		// We want to add a "booster" radius to the jump wall collision checks,
		// because we may be jumping across a slight gap between the poly the agent
		// is currently on, and the start of the platform above (the jump wall).
		// The size of this boost will depend on how far we intend to allow to being
		// in a "jump mode", but bear in mind the user should create a lip on the platform,
		// so it shouldn't have to be that far in order to work.
		u32 boost = r_mesh.get_baked_agent_radius();

		for (u32 n = 0; n < r_mesh.get_num_walls(); n++) {
			if (r_mesh.is_link_internal_up_or_down(n)) {
				jump_wall_ids.push_back(n);

				IPoint3 a, b;
				r_mesh.get_wall_verts3(n, a, b);
				
				IRect3 bound;
				bound.position = a;
				bound.expand_to_fast(b);
				bound.increment_size();

				bound.grow(boost);

				jump_wall_bounds.push_back(bound);
			}
		}
		
		
		XZFinder finder;
		finder.build(jump_wall_bounds);
	

		log(String("find_jump_ups : found ") + jump_wall_ids.size() + " internal jump walls.");

		// Now calculate which bounds intersect in turn for each poly.
		// This isn't super optimized, but there shouldn't be that many jump walls per mesh...
		for (u32 n = 0; n < r_mesh.get_num_polys(); n++) {
			IRect2 poly_bound = r_mesh.get_poly_bound2(n);
			PolyExtra &ex = r_mesh.get_poly_extra(n);
			
			Vector<XZFinder::CellResult> cells;
			finder.find_cells(poly_bound, cells);
			
			for (u32 c=0; c<cells.size(); c++)
			{
				const XZFinder::CellResult &cell = cells[c];
				
				for (u32 r=0; r<cell.num_ids; r++)
				{
					u32 w = cell.ids[r];
					
					if (jump_wall_bounds[w].get_rect2().intersects(poly_bound)) {
						// New requirement.
						// For a jump up, the poly MUST be on the drop down list for the edge.
						// This ensures that there is no passing through solid voxel areas (during the bake).
						// It also ensures there is a valid path up.
						u32 jump_info_id = r_mesh.get_wall(jump_wall_ids[w]).jump_info_id;
						if (jump_info_id == UINT32_MAX) {
							continue;
						}
						const Mesh::EdgeJumpInfo &jump_info = r_mesh.jump_data.edge_jump_info[jump_info_id];
						
						bool found = false;
						for (u32 d = 0; d < jump_info.num_drop_polys; d++) {
							u32 drop_poly_id = r_mesh.drop_data.polys[jump_info.first_drop_poly + d];
							if (drop_poly_id == n) {
								found = true;
								break;
							}
						}
						if (!found) {
							continue;
						}
						
							   // First.
						if (ex.jump_up_id == UINT32_MAX) {
							// Create a new "JumpUp"
							ex.jump_up_id = r_mesh.jump_data.poly_jump_ups.size();
							Mesh::PolyJumpUp &j = r_mesh.jump_data.poly_jump_ups.request();
							
								   // Fill it with the wall ID.
							j.first_jump_wall = r_mesh.jump_data.poly_jump_up_wall_ids.size();
							j.num_jump_walls = 1;
							r_mesh.jump_data.poly_jump_up_wall_ids.push_back(jump_wall_ids[w]);
						} else {
							// There is an existing JumpUp.
							// Let's add to it.
							Mesh::PolyJumpUp &j = r_mesh.jump_data.poly_jump_ups[ex.jump_up_id];
							j.num_jump_walls += 1;
							r_mesh.jump_data.poly_jump_up_wall_ids.push_back(jump_wall_ids[w]);
						}
					}
					
				} // for r
			} // for c


#if 0
			for (u32 w = 0; w < jump_wall_ids.size(); w++) {
				if (jump_wall_bounds[w].get_rect2().intersects(poly_bound)) {
					// New requirement.
					// For a jump up, the poly MUST be on the drop down list for the edge.
					// This ensures that there is no passing through solid voxel areas (during the bake).
					// It also ensures there is a valid path up.
					u32 jump_info_id = r_mesh.get_wall(jump_wall_ids[w]).jump_info_id;
					if (jump_info_id == UINT32_MAX) {
						continue;
					}
					const Mesh::EdgeJumpInfo &jump_info = r_mesh.jump_data.edge_jump_info[jump_info_id];

					bool found = false;
					for (u32 d = 0; d < jump_info.num_drop_polys; d++) {
						u32 drop_poly_id = r_mesh.drop_data.polys[jump_info.first_drop_poly + d];
						if (drop_poly_id == n) {
							found = true;
							break;
						}
					}
					if (!found) {
						continue;
					}

					// First.
					if (ex.jump_up_id == UINT32_MAX) {
						// Create a new "JumpUp"
						ex.jump_up_id = r_mesh.jump_data.poly_jump_ups.size();
						Mesh::PolyJumpUp &j = r_mesh.jump_data.poly_jump_ups.request();

						// Fill it with the wall ID.
						j.first_jump_wall = r_mesh.jump_data.poly_jump_up_wall_ids.size();
						j.num_jump_walls = 1;
						r_mesh.jump_data.poly_jump_up_wall_ids.push_back(jump_wall_ids[w]);
					} else {
						// There is an existing JumpUp.
						// Let's add to it.
						Mesh::PolyJumpUp &j = r_mesh.jump_data.poly_jump_ups[ex.jump_up_id];
						j.num_jump_walls += 1;
						r_mesh.jump_data.poly_jump_up_wall_ids.push_back(jump_wall_ids[w]);
					}
				}
			} // for w

#endif
		} // for n
	}
	
	
	void JumpFinder::find_jumps(Mesh &r_mesh) {
		//r_mesh.jump_data.clear();

#if 0
	data.clear();

	for (u32 w = 0; w < r_mesh.get_num_walls(); w++) {
		r_mesh._walls[w].jump_info_id = UINT32_MAX;
	}

	data.wall_jump_info.resize(r_mesh.get_num_walls());
	data.wall_jump_info.fill(UINT32_MAX);

	// Find all walls that are connecting walls.
	for (u32 n = 0; n < r_mesh.get_num_walls(); n++) {
		if (r_mesh.is_link_internal_jump_down(n)) {
			find_wall_jumps(r_mesh, n);
		}
	}

	// Finalize the jumps.
	for (u32 w = 0; w < data.wall_jump_info.size(); w++) {
		u32 jump_info_id = data.wall_jump_info[w];
		if (jump_info_id != UINT32_MAX) {
			const JumpInfo &source_jump_info = data.jump_infos[jump_info_id];
			Mesh::InternalJumpInfo &dest_jump_info = get_or_create_internal_jump_info(r_mesh, w);

			dest_jump_info.first_jump_wall = r_mesh.jump_data.jump_wall_ids.size();
			dest_jump_info.num_jump_walls = source_jump_info.to_wall_id.size();

			for (u32 n = 0; n < source_jump_info.to_wall_id.size(); n++) {
				u32 jump_wall_id = source_jump_info.to_wall_id[n];
				r_mesh.jump_data.jump_wall_ids.push_back(jump_wall_id);
			}

#ifdef JUMP_FINDER_USE_OLD_DROP_POLY_METHOD
			dest_jump_info.first_jump_poly = r_mesh.jump_data.jump_poly_ids.size();
			dest_jump_info.num_jump_polys = source_jump_info.to_poly_id.size();

			for (u32 n = 0; n < source_jump_info.to_poly_id.size(); n++) {
				u32 jump_poly_id = source_jump_info.to_poly_id[n];
				r_mesh.jump_data.jump_poly_ids.push_back(jump_poly_id);
			}
#endif
		}
	}
#endif
		// Jump links.
		for (u32 n=0; n<r_mesh.jump_data.internal_jump_links.size(); n++)
		{
			// 2551 source wall.
			const CompactMesh::JumpEdge &jump = r_mesh.jump_data.internal_jump_links[n];
			
			Mesh::EdgeJumpInfo &dest_jump_info = get_or_create_internal_jump_info(r_mesh, jump.from_edge_id);
			
			if (dest_jump_info.num_jump_link_walls == 0)
			{
				dest_jump_info.first_jump_link_wall = jump.first_to_edge;
				dest_jump_info.num_jump_link_walls = jump.num_to_edges;
			}
		}
		
			   // Drop polys.
		for (u32 n = 0; n < r_mesh.drop_data.edges.size(); n++) {
			const CompactMesh::DropEdge &de = r_mesh.drop_data.edges[n];
			Mesh::EdgeJumpInfo &dest_jump_info = get_or_create_internal_jump_info(r_mesh, de.edge_id);
			dest_jump_info.first_drop_poly = de.first_drop_poly;
			dest_jump_info.num_drop_polys = de.num_drop_polys;
		}
		
		find_jump_ups(r_mesh);
	}
	
} //namespace NavPhysics
