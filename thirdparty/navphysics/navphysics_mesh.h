// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_agent.h"
#include "navphysics_common.h"
#include "navphysics_poi.h"
#include "navphysics_pointf.h"
#include "navphysics_pointi.h"
#include "navphysics_poly_finder.h"
#include "navphysics_rect.h"
#include "navphysics_structs.h"
#include "navphysics_transform.h"
#include "navphysics_vector.h"

namespace NavPhysics {

// For loading / saving / baking.
struct CompactMesh {
	struct Params {
		f32 agent_radius = 0.5;
		f32 agent_height = 1.5;
		f32 agent_max_jump = 0;
		f32 agent_max_drop = 0;
		f32 exit_lip = 0.1;
	} params;

	struct DropEdge {
		u32 edge_id = 0;
		u32 first_drop_poly = 0;
		u32 num_drop_polys = 0;
	};

	struct JumpEdge {
		u32 from_edge_id = 0;
		u32 first_to_edge = 0;
		u32 num_to_edges = 0;
	};

	struct Data {
		Span<IPoint3> verts;
		Span<u32> indices;
		Span<u32> poly_num_indices;
		Span<u8> edge_flags;
	};

	Data floor;
	Data ceiling;

	ModelBound bound;

	Span<DropEdge> drop_edges;
	Span<u32> drop_polys;
	Span<JumpEdge> jump_edges;
	Span<u32> jump_to_edges;
};

struct CompactMeshData {
	CompactMesh::Params params;

	struct Data {
		Vector<IPoint3> verts;
		Vector<u32> indices;
		Vector<u32> poly_num_indices;
		Vector<u8> edge_flags;

		void to_compact_mesh(CompactMesh::Data &r_data) const {
			r_data.verts = verts.span();
			r_data.indices = indices.span();
			r_data.poly_num_indices = poly_num_indices.span();
			r_data.edge_flags = edge_flags.span();
		}
	};

	Data floor;
	Data ceiling;

	// Integer to model space.
	ModelBound bound;

	Vector<CompactMesh::DropEdge> drop_edges;
	Vector<u32> drop_polys;
	Vector<CompactMesh::JumpEdge> jump_edges;
	Vector<u32> jump_to_edges;

	void to_compact_mesh(CompactMesh &r_mesh) const {
		floor.to_compact_mesh(r_mesh.floor);
		ceiling.to_compact_mesh(r_mesh.ceiling);
		r_mesh.bound = bound;
		r_mesh.drop_edges = drop_edges.span();
		r_mesh.drop_polys = drop_polys.span();
		r_mesh.jump_edges = jump_edges.span();
		r_mesh.jump_to_edges = jump_to_edges.span();
	}
};

class Mesh {
	friend class Loader;
	friend class MeshInstance;
	friend class MeshFuncs;
	friend class MeshExtender;
	friend class JumpFinder;
	friend class BSP;
	friend class PolyFinder;
	friend class Planner;
	friend class ZonePlanner;

	TVector<u32> _inds_next;

	struct SubMesh {
		TVector<IPoint3> verts;
		TVector<FPoint3> fverts3;

		TVector<u32> inds;
		TVector<Poly> polys;
		TVector<IRect3> poly_bounds;

		u32 get_num_polys() const { return polys.size(); }
		u32 get_num_verts() const { return verts.size(); }
		u32 get_num_fverts() const { return fverts3.size(); }

		PolyFinder poly_finder;

		void clear() {
			verts.clear();
			fverts3.clear();
			inds.clear();
			polys.clear();
			poly_bounds.clear();
		}
	};

	SubMesh ceiling;
	SubMesh floor;

	ModelBound model_bound;

	TVector<u32> _links;
	TVector<Wall> _walls;
	Vector<PolyExtra> _polys_extra;

	Vector<Narrowing> _narrowings;
	Vector<Area> _areas;
	Vector<AreaLink> _area_links;

	Vector<Zone> _zones;
	Vector<ZoneLink> _zone_links;

	// Each ceiling link is a ceiling poly ID,
	// a number of these are referenced from PolyExtra
	// and enable quickly finding height from the floor poly.
	Vector<u32> _ceiling_links;

	// Points of Interest (Baked).
	Vector<POI> _POIs;

	struct WallPair {
		u32 vert_ids[2] = {};
		//		bool contains_vert(u32 p_vert_id) const {
		//			return (vert_ids[0] == p_vert_id) || (vert_ids[1] == p_vert_id);
		//		}
	};

	struct Data {
		struct ConnectionGroup {
			Vector<u32> wall_ids; // Prior to extending
			Vector<WallPair> wall_pairs; // For re-finding after extending
		};

		ConnectionGroup connections[(u32)WallConnectionType::WALL_CONN_MAX];

		// These are used at runtime to detect possible jumps
		// between meshes.
		TVector<u32> external_wall_ids_final;

		TVector<u32> lipped_wall_ids;

		// We can't do anything with a mesh that hasn't been loaded
		// correctly and has no polys.
		bool is_valid = false;

		void clear_connection_wall_pairs() {
			for (u32 n = 0; n < (u32)WallConnectionType::WALL_CONN_MAX; n++) {
				connections[n].wall_pairs.clear();
			}
		}
	} data;

public:
	//	struct MeshParams {
	//		f32 agent_radius = 0.5;
	//		f32 agent_height = 1.5;
	//		f32 agent_max_jump = 0;
	//		f32 agent_max_drop = 0;
	//		f32 exit_lip = 0.1;
	//	};

	bool is_valid() const { return data.is_valid; }
	const ModelBound &get_model_bound() const { return model_bound; }

private:
	CompactMesh::Params mesh_params;

	struct ExtensionData {
		u32 orig_num_inds = 0;
		u32 orig_num_verts = 0;
		u32 orig_num_polys = 0;

		u32 agent_radius = 0;
		u32 agent_height = 0;
		u32 agent_max_jump = 0;
		u32 agent_max_drop = 0;

		u32 agent_lip = 1000;

	} extension_data;

	// Stored from an Edge.
	// Jump link to another wall,
	// or to a drop poly below.
	struct EdgeJumpInfo {
		u32 first_jump_link_wall = 0;
		u32 num_jump_link_walls = 0;
		u32 first_drop_poly = 0;
		u32 num_drop_polys = 0;
	};

	struct PolyJumpUp {
		u32 first_jump_wall = 0;
		u32 num_jump_walls = 0;
	};

	struct JumpData {
		Vector<u32> poly_jump_up_wall_ids;
		Vector<u32> jump_link_wall_ids;
		Vector<EdgeJumpInfo> edge_jump_info;
		Vector<PolyJumpUp> poly_jump_ups;
		Vector<CompactMesh::JumpEdge> internal_jump_links;
		void clear() {
			poly_jump_up_wall_ids.clear();
			jump_link_wall_ids.clear();
			edge_jump_info.clear();
			poly_jump_ups.clear();
			internal_jump_links.clear();
		}

	} jump_data;

	struct DropData {
		Vector<CompactMesh::DropEdge> edges;
		Vector<u32> polys;
		void clear() {
			edges.clear();
			polys.clear();
		}
	} drop_data;

	//	freal _f32_to_fp_scale;
	//	FPoint3 _f32_to_fp_offset;

	//	freal _fp_to_f32_scale;
	//	FPoint3 _fp_to_f32_offset;

	//AABB _aabb;
	AABB _extended_aabb;

	u32 _mesh_id = UINT32_MAX;
	u32 _map_id = UINT32_MAX;

	u32 _mesh_id_map_slot = UINT32_MAX;

public:
	static bool _timestep_initialized;
	static freal _inverse_timestep;
	static freal _timestep;
	static u64 _tick;
	static u32 _ticks_per_sec;
	//static freal _tps_force_fudge;

	void clear(bool p_preserve_extended_data = false) {
		if (!p_preserve_extended_data) {
			floor.clear();
			ceiling.clear();

			_polys_extra.clear();

			for (u32 i = 0; i < (u32)WallConnectionType::WALL_CONN_MAX; i++) {
				data.connections[i].wall_ids.clear();
				data.connections[i].wall_pairs.clear();
			}

			data.lipped_wall_ids.clear();
		}

		_inds_next.clear();
		_links.clear();
		_walls.clear();
		_narrowings.clear();
		_POIs.clear();
		drop_data.clear();
		jump_data.clear();
		data.is_valid = false;
		model_bound.reset();
	}

	const AABB &get_extended_aabb() const { return _extended_aabb; }

	POI &get_poi(u32 p_id) { return _POIs[p_id]; }
	POI &request_poi(u32 &r_id) {
		r_id = _POIs.size();
		_POIs.resize(r_id + 1);
		return get_poi(r_id);
	}

	u32 get_mesh_id() const { return _mesh_id; }

	void set_map_id(u32 p_id, u32 p_slot_id) {
		_map_id = p_id;
		_mesh_id_map_slot = p_slot_id;
	}
	u32 get_map_id(u32 &r_slot_id) const {
		r_slot_id = _mesh_id_map_slot;
		return _map_id;
	}

	const CompactMesh::Params &get_mesh_params() const { return mesh_params; }
	const PolyExtra &get_poly_extra(u32 p_idx) const { return _polys_extra[p_idx]; }
	u32 get_baked_agent_radius() const { return extension_data.agent_radius; }

protected:
	// Accessors.

	// Indices.
	u32 get_ind(u32 p_idx, bool p_ceiling = false) const { return p_ceiling ? ceiling.inds[p_idx] : floor.inds[p_idx]; }
	u32 get_num_inds(bool p_ceiling = false) const { return p_ceiling ? ceiling.inds.size() : floor.inds.size(); }

	u32 get_ind_next(u32 p_idx) const { return _inds_next[p_idx]; }

	// Verts.
	const IPoint3 &get_vert(u32 p_idx, bool p_ceiling = false) const { return p_ceiling ? ceiling.verts[p_idx] : floor.verts[p_idx]; }
	IPoint2 get_vert2(u32 p_idx, bool p_ceiling = false) const { return p_ceiling ? ceiling.verts[p_idx].xz() : floor.verts[p_idx].xz(); }
	u32 get_num_verts(bool p_ceiling = false) const { return p_ceiling ? ceiling.get_num_verts() : floor.get_num_verts(); }

	FPoint2 get_fvert(u32 p_idx, bool p_ceiling = false) const { return get_fvert3(p_idx, p_ceiling).xz(); }
	const FPoint3 &get_fvert3(u32 p_idx, bool p_ceiling = false) const { return p_ceiling ? ceiling.fverts3[p_idx] : floor.fverts3[p_idx]; }

	// Links.
	u32 get_link(u32 p_idx) const { return _links[p_idx]; }
	u32 get_num_links() const { return _links.size(); }
	const u32 *get_links_ptr() const { return _links.ptr(); }

	bool is_link_hard(u32 p_idx) const { return get_link(p_idx) & (u32)LinkFlags::LINK_FLAG_HARD; }
	bool is_link_external(u32 p_idx) const { return get_link(p_idx) & (u32)LinkFlags::LINK_FLAG_EXTERNAL; }
	bool is_link_internal(u32 p_idx) const { return get_link(p_idx) & ((u32)LinkFlags::LINK_FLAG_INTERNAL_JUMP_UP | (u32)LinkFlags::LINK_FLAG_INTERNAL_JUMP_DOWN | (u32)LinkFlags::LINK_FLAG_INTERNAL_JUMP_ACCEPTOR); }
	bool is_link_internal_up_or_down(u32 p_idx) const { return get_link(p_idx) & ((u32)LinkFlags::LINK_FLAG_INTERNAL_JUMP_UP | (u32)LinkFlags::LINK_FLAG_INTERNAL_JUMP_DOWN); }
	bool is_link_internal_jump_up(u32 p_idx) const { return get_link(p_idx) & ((u32)LinkFlags::LINK_FLAG_INTERNAL_JUMP_UP); }
	bool is_link_internal_jump_down(u32 p_idx) const { return get_link(p_idx) & ((u32)LinkFlags::LINK_FLAG_INTERNAL_JUMP_DOWN); }

	bool is_link_regular(u32 p_idx) const { return (get_link(p_idx) &
														   ((u32)LinkFlags::LINK_FLAG_INTERNAL_JUMP_UP |
																   (u32)LinkFlags::LINK_FLAG_INTERNAL_JUMP_DOWN |
																   (u32)LinkFlags::LINK_FLAG_INTERNAL_JUMP_ACCEPTOR |
																   (u32)LinkFlags::LINK_FLAG_EXTERNAL |
																   (u32)LinkFlags::LINK_FLAG_HARD)) == 0; }

	// Walls.
	const Wall &get_wall(u32 p_idx) const { return _walls[p_idx]; }
	u32 get_num_walls() const { return _walls.size(); }

	// Polys.
	u32 get_num_polys(bool p_ceiling = false) const { return p_ceiling ? ceiling.get_num_polys() : floor.get_num_polys(); }

public:
	const Poly &get_poly(u32 p_idx, bool p_ceiling = false) const { return p_ceiling ? ceiling.polys[p_idx] : floor.polys[p_idx]; }

protected:
	Poly &get_poly(u32 p_idx, bool p_ceiling = false) { return p_ceiling ? ceiling.polys[p_idx] : floor.polys[p_idx]; }

	PolyExtra &get_poly_extra(u32 p_idx) { return _polys_extra[p_idx]; }
	const IRect3 &get_poly_bound(u32 p_idx, bool p_ceiling = false) const { return p_ceiling ? ceiling.poly_bounds[p_idx] : floor.poly_bounds[p_idx]; }
	IRect2 get_poly_bound2(u32 p_idx, bool p_ceiling = false) const { return p_ceiling ? ceiling.poly_bounds[p_idx].get_rect2() : floor.poly_bounds[p_idx].get_rect2(); }

	u32 get_poly_verts(u32 p_poly_id, IPoint3 *r_verts, u32 p_max_verts, bool p_ceiling = false) const {
		const Poly &poly = get_poly(p_poly_id, p_ceiling);
		u32 num_verts = MIN(poly.num_inds, p_max_verts);
		for (u32 n = 0; n < num_verts; n++) {
			u32 ind = get_ind(poly.first_ind + n);
			r_verts[n] = get_vert(ind);
		}
		return num_verts;
	}

	// Zones.
	const Zone &get_poly_zone(u32 p_idx) const {
		NP_DEV_ASSERT(get_poly_extra(p_idx).zone_id != UINT32_MAX);
		return _zones[get_poly_extra(p_idx).zone_id];
	}

	const Zone &get_zone(u32 p_idx) const { return _zones[p_idx]; }
	u32 get_num_zones() const { return _zones.size(); }
	const ZoneLink &get_zone_link(u32 p_idx) const { return _zone_links[p_idx]; }

	// Narrowings.
	const Narrowing &get_narrowing(u32 p_idx) const { return _narrowings[p_idx]; }
	u32 get_num_narrowings() const { return _narrowings.size(); }
	u32 get_num_areas() const { return _areas.size(); }

	void debug_poly(u32 p_poly_id) const;

	// Conversion helpers.
public:
	i32 dist_float_to_fixed_point(freal p_dist) const {
		//return Math::round32(p_dist * _f32_to_fp_scale);
		return Math::round32(p_dist * model_bound.quantize_scale);
	}

	IPoint3 dist_float_to_fixed_point(const FPoint3 &p_pt) const {
		//return IPoint3::round_from(p_pt * _f32_to_fp_scale);
		return IPoint3::round_from(p_pt * model_bound.quantize_scale);
	}

	IPoint2 dist_float_to_fixed_point(const FPoint2 &p_pt) const {
		//return IPoint2::round_from(p_pt * _f32_to_fp_scale);
		return IPoint2::round_from(p_pt * model_bound.quantize_scale);
	}

	freal dist_fixed_point_to_float(i32 p_v) const {
		//return p_v * _fp_to_f32_scale;
		return p_v * model_bound.quantize_inv_scale;
	}

	FPoint3 dist_fixed_point_to_float(const IPoint3 &p_pt) const {
		FPoint3 pt = p_pt.to_f32();
		//return pt * _fp_to_f32_scale;
		return pt * model_bound.quantize_inv_scale;
	}

	FPoint2 dist_fixed_point_to_float(const IPoint2 &p_pt) const {
		FPoint2 pt = p_pt.to_f32();
		return pt * model_bound.quantize_inv_scale;
	}

	IPoint3 float_to_fixed_point(const FPoint3 &p_pt) const {
		return model_bound.to_integer_space(p_pt);
		//		FPoint3 res;
		//		res.x = (p_pt.x + _f32_to_fp_offset.x) * _f32_to_fp_scale;
		//		res.y = (p_pt.y + _f32_to_fp_offset.y) * _f32_to_fp_scale;
		//		res.z = (p_pt.z + _f32_to_fp_offset.z) * _f32_to_fp_scale;
		//		return IPoint3::round_from(res);
	}

	FPoint3 fixed_point_to_float(const IPoint3 p_pt) const {
		return model_bound.to_model_space(p_pt);
		//		FPoint3 res;
		//		res.x = (p_pt.x * _fp_to_f32_scale) + _fp_to_f32_offset.x;
		//		res.y = (p_pt.y * _fp_to_f32_scale) + _fp_to_f32_offset.y;
		//		res.z = (p_pt.z * _fp_to_f32_scale) + _fp_to_f32_offset.z;
		//		return res;
	}

protected:
	//	FPoint2 fixed_point_vel_to_float(const IPoint2 &p_vel) const {
	//		return FPoint2(p_vel.x, p_vel.y) * _fp_to_f32_scale;
	//	}

	IPoint2 float2_to_fixed_point2(const FPoint2 p_pt) const {
		return model_bound.to_integer_space(p_pt);
		//		IPoint2 res;
		//		res.x = (p_pt.x + _f32_to_fp_offset.x) * _f32_to_fp_scale;
		//		res.y = (p_pt.y + _f32_to_fp_offset.z) * _f32_to_fp_scale;
		//		return res;
	}

	FPoint2 fixed_point2_to_float2(const IPoint2 p_pt) const {
		return model_bound.to_model_space(p_pt);
		//		FPoint2 res;
		//		res.x = (p_pt.x * _fp_to_f32_scale) + _fp_to_f32_offset.x;
		//		res.y = (p_pt.y * _fp_to_f32_scale) + _fp_to_f32_offset.z;
		//		return res;
	}

	FPoint3 fixed_point2_to_float(const IPoint2 p_pt) const {
		FPoint2 pt2 = fixed_point2_to_float2(p_pt);
		return FPoint3::make(pt2.x, 0, pt2.y);
	}

private:
	/////////////////////////////////
	bool poly_contains_point(u32 p_poly_id, const IPoint2 &p_pt, bool p_ceiling = false) const;
	bool poly_contains_point_debug(u32 p_poly_id, const IPoint2 &p_pt) const;

	bool poly_contains_vert(u32 p_poly_id, u32 p_vert_id) const;
	bool wall_in_front_cross(u32 p_wall_id, const IPoint2 &p_pt) const;
	i64 wall_cross(u32 p_wall_id, const IPoint2 &p_pt) const;

	// Returns height in local space.
	freal find_float_height_on_poly_plane(u32 p_poly_id, const IPoint2 &p_pt, bool p_ceiling = false) const;

	// Returns height in local fixed point space.
	i32 find_height_on_poly_plane(u32 p_poly_id, const IPoint2 &p_pt, bool p_ceiling = false) const;

	freal get_distance_from_wall_edge(u32 p_wall_id, const IPoint2 &p_pt) const;

	void _check_for_duplicate_verts();

	enum TraceResult {
		TR_CLEAR,
		TR_SLIDE,
		TR_LIMIT,
	};
	struct TraceInfo {
		u32 poly_id = UINT32_MAX;
		u32 slide_wall = UINT32_MAX;
		IPoint2 hit_point;
	};
	enum MoveResult {
		MR_OK,
		MR_LIMIT,
	};

public:
	struct MoveInfo {
		u32 poly_id = UINT32_MAX;
		u32 wall_id = UINT32_MAX;
		IPoint2 pos_reached;

		// If we cross to a different mesh instance,
		// there will be a remaining velocity,
		// and we should store and use this on the remaining
		// move instead of using the full velocity (which will
		// result in a double move).
		// IPoint2 remaining_velocity;

		// This isn't true momentum (as in physics)
		// but starts at the initial move velocity length,
		// then is reduced after hitting walls, but not simply
		// by changing polys on a clear path.
		float momentum = 0;

		Agent *agent = nullptr;
		MeshInstance *mesh_instance = nullptr;

		// Exit info
		u32 prev_mesh_instance_id = UINT32_MAX;
		u32 new_mesh_instance_id = UINT32_MAX;

		u32 map_id = UINT32_MAX;
		u32 agent_id = UINT32_MAX;

		bool on_floor = true;

		// Jump links
		//JumpLinkInfo jump;

		//u32 jump_wall_id = UINT32_MAX;
		//IPoint2 jump_target_pos;

		freal remaining_velocity = 0; // For continuing a move after jumping a wall.
	};

	String fverts_to_string() const;
	String verts_to_string() const;

	struct SVGPoint {
		IPoint2 pos;
		u32 label;
		SVGPoint(const IPoint2 p_pos, u32 p_label) {
			pos = p_pos;
			label = p_label;
		}
		SVGPoint() = default;
	};

	bool svg_export(String p_filename, u32 p_start_poly = 0) const;
	bool svg_export_custom(String p_filename, const Vector<u32> &p_walls, const Vector<u32> &p_polys, const Vector<SVGPoint> p_points) const;
	void svg_scale_point(const IPoint2 &p_pt, i32 &r_x, i32 &r_y) const {
		r_x = p_pt.x / 65;
		r_y = p_pt.y / 65;
	}

	// Simple fast ray tracing routine for AI queries.
	bool ray_test_xz(const LocalPoint3 &p_from, const LocalPoint3 &p_to) const;

private:
	String _svg_header(float p_scale = 1) const;
	void modify_velocity_for_poly_slope(const MoveInfo &p_info, IPoint2 &r_vel, u32 p_poly_id) const;
	void modify_velocity_for_poly_wall(const MoveInfo &p_info, float &r_vel, u32 p_poly_id, u32 p_wall_id) const;
	void slide_move_on_blocks(u32 p_poly_from_id, u32 p_poly_id, const IPoint2 &p_from, IPoint2 &r_vel, const MoveInfo &p_info) const;

	MoveResult recursive_move(i32 p_depth, IPoint2 p_from, IPoint2 p_vel, u32 p_poly_id, u32 p_poly_from_id, u32 p_hug_wall_id, MoveInfo &r_info) const;
	TraceResult recursive_trace(i32 p_depth, IPoint2 p_from, const IPoint2 &p_to, u32 p_poly_id, TraceInfo &r_info) const;

	IPoint2 _calculate_position_along_wall(u32 p_wall_id, freal p_fraction) const;

	enum class CrossLinkResult {
		FAILED,
		CROSSED_TO_NEW_MESH,
		CROSSED_INTERNAL,
	};

	CrossLinkResult cross_internal_or_external_link(u32 p_wall_id, const IPoint2 &p_from, const IPoint2 &p_vel, MoveInfo &r_info) const;
	freal _calculate_jump_range_from_momentum(freal p_momentum, bool p_apply_minimum) const;
	i32 _estimate_height_after_ledge_jump(const Agent &p_agent, i32 p_agent_height, freal p_forward_velocity, freal p_dist_to_ledge) const;

	enum class JumpWithinMeshResult {
		FAILED,
		CROSSED_TO_WALL,
		CROSSED_TO_POLY,
	};

	JumpWithinMeshResult jump_within_mesh(Agent &r_agent, u32 p_source_wall_id, const IPoint2 &p_from, const IPoint2 &p_vel, MoveInfo &r_info) const;

	bool _can_jump_to_wall(const Agent &p_agent, u32 p_dest_wall_id, const IPoint3 &p_from, IPoint3 &p_to) const;
	bool move_to_new_mesh(const IPoint2 &p_from, const IPoint2 &p_vel, MoveInfo &r_info) const;
	bool bounce_on_wall(u32 p_wall_id, IPoint2 &r_vel, float &r_momentum) const;

	// utility funcs
	bool wall_find_intersect(u32 p_wall_id, const IPoint2 &p_from, const IPoint2 &p_to, IPoint2 &r_hit) const;
	bool find_lines_intersect_integer(const IPoint2 &p_from_a, const IPoint2 &p_to_a, const IPoint2 &p_from_b, const IPoint2 &p_to_b, IPoint2 &r_hit) const;
	bool wall_segments_find_intersect(u32 p_wall_id, const IPoint2 &p_from, const IPoint2 &p_to, IPoint2 &r_hit) const;
	bool find_line_segments_intersect_integer(const IPoint2 &p_from_a, const IPoint2 &p_to_a, const IPoint2 &p_from_b, const IPoint2 &p_to_b, IPoint2 &r_hit) const;
	void _find_last_ditch_poly(Agent &r_agent, u32 p_poly_id, const FPoint3 &p_pt_local, const IPoint2 &p_pt_local_FP, freal &r_best_fit) const;

	void _unit_test_find_lines_intersect_integer();

	// helpers
	bool debug_check_agent_integrity(const IPoint2 &p_pos, u32 p_poly_id, u32 p_hug_wall_id) const;

	void get_wall_verts(u32 p_wall_id, IPoint2 &r_a, IPoint2 &r_b) const {
		u32 ind_a = get_ind(p_wall_id);
		u32 ind_b = get_ind_next(p_wall_id);
		NP_DEV_ASSERT(ind_a != ind_b);
		r_a = get_vert(ind_a).xz();
		r_b = get_vert(ind_b).xz();
	}

public:
	void get_wall_verts3(u32 p_wall_id, IPoint3 &r_a, IPoint3 &r_b) const {
		u32 ind_a = get_ind(p_wall_id);
		u32 ind_b = get_ind_next(p_wall_id);
		NP_DEV_ASSERT(ind_a != ind_b);
		r_a = get_vert(ind_a);
		r_b = get_vert(ind_b);
	}
	IPoint3 get_wall_center(u32 p_wall_id) const {
		IPoint3 a, b;
		get_wall_verts3(p_wall_id, a, b);

		// There will be a small bucket error here.
		return a + ((b - a) / 2);
	}

private:
	void get_swapped_wall_verts(u32 p_wall_id, IPoint2 &r_a, IPoint2 &r_b) const {
		u32 ind_a = get_ind(p_wall_id);
		u32 ind_b = get_ind_next(p_wall_id);
		NP_DEV_ASSERT(ind_a != ind_b);

		if (get_wall(p_wall_id).verts_swapped) {
			SWAP(ind_a, ind_b);
		}
		r_a = get_vert(ind_a).xz();
		r_b = get_vert(ind_b).xz();
	}

	void _log(const String &p_string, int p_depth = 0) const;

	// Check signs of two signed numbers
	bool same_signs(i32 p_a, i32 p_b) const {
		// check this for bugs, there was an error in the precedence in the gdscript
		return (p_a ^ p_b) >= 0;
	}
	bool same_signs64(i64 p_a, i64 p_b) const {
		return (p_a ^ p_b) >= 0;
	}

public:
	FPoint3 local_point_to_point3_on_poly(const IPoint2 &p_pt, u32 p_poly_id) const {
		NP_DEV_ASSERT(p_poly_id != UINT32_MAX);
		FPoint3 res = fixed_point2_to_float(p_pt);
		res.y = find_float_height_on_poly_plane(p_poly_id, p_pt);
		return res;
	}

	u32 find_poly_within(const IPoint2 &p_pt, u32 p_poly_id_hint = UINT32_MAX) const;

	bool try_internal_jump_up_from_poly(Agent &r_agent, const IPoint2 &p_from, const IPoint2 &p_to, i32 p_ceiling_height, IPoint2 &r_agent_velocity) const;
	u32 find_best_poly_within(const IPoint3 &p_pt, i32 p_max_drop, i32 p_max_step_up, u32 *r_goodness_of_fit = nullptr) const;
	u32 find_best_jump_poly_within(const Agent &p_agent, const JumpFinderDataLocal &p_jl, i32 p_max_drop, i32 p_max_step_up, u32 &r_goodness_of_fit) const;

	bool find_best_poly_within_last_ditch_FINAL(Agent &r_agent, const FPoint3 &p_pt_local, const IPoint2 &p_pt2) const;

	bool find_ceiling_height(u32 p_floor_poly_id, i32 p_minimum_ceiling_height, const IPoint2 &p_pt, i32 &r_ceiling_height, u32 &r_ceiling_poly_id_hint) const;

	void init(np_handle p_handle) {
		_unit_test_find_lines_intersect_integer();
	}

	/*
	void refresh_local_agent_position_from_fixed_point(Agent &r_agent) const {
		r_agent.fpos3 = fixed_point_to_float(r_agent.get_pos());
	}
*/
};

} // namespace NavPhysics
