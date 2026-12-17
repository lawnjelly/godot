// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_baker.h"

namespace NavPhysics {

class PostProcess {
	struct OpenVert {
		u32 v_idx = 0;
		i32 x = 0;
		bool operator<(const OpenVert &p_o) const {
			return x < p_o.x;
		}
	};

	struct SplitVert {
		u32 v_idx = 0;
		u64 dot = 0;
		bool operator<(const SplitVert &p_o) const {
			return dot < p_o.dot;
		}
	};

	u64 _make_edge_key(u32 p_a, u32 p_b) const;

	void _calc_poly_metrics_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<IPoint3> &p_verts,
			PolyGeom::MetricsXZ &r_metrics) const;
	bool _is_poly_coplanar_y(const Vector<Baker::NavPolyVert> &p_poly, const Vector<IPoint3> &p_verts,
			u64 p_max_y_deviation) const;
	bool _is_poly_valid_strict(const Vector<Baker::NavPolyVert> &p_poly, const Vector<IPoint3> &p_verts,
			u64 p_max_y_deviation, u64 p_min_edge_sq, u64 p_min_alt_sq, u32 p_min_sin_sq_q30) const;
	bool _diagonal_preserves_quality_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<IPoint3> &p_verts,
			u32 p_i, u32 p_j, u64 p_min_edge_sq, u64 p_min_alt_sq, u32 p_min_sin_sq_q30) const;

	void _unpack_polys(const Baker::NavMeshData &p_mesh, Vector<Vector<Baker::NavPolyVert>> &r_polys) const;
	void _pack_polys(const Vector<Vector<Baker::NavPolyVert>> &p_polys, Baker::NavMeshData &r_mesh) const;
	void _split_poly_diagonal(const Vector<Baker::NavPolyVert> &p_poly, u32 p_lo, u32 p_hi,
			Vector<Baker::NavPolyVert> &r_sub1, Vector<Baker::NavPolyVert> &r_sub2) const;
	void _emit_poly(const Vector<Baker::NavPolyVert> &p_poly,
			Vector<Baker::NavPolyVert> &r_out_verts, Vector<Baker::NavPoly> &r_out_polys) const;
	
	
	void _dbg_dump(const Baker::NavMeshData &p_mesh, const char *p_stage, const Baker::DebugProbe *p_dbg) const {
#ifdef NP_DEV_ENABLED
		if (p_dbg != nullptr && p_dbg->enabled) {
			debug_dump_near(p_mesh, p_stage, p_dbg->center_q.x, p_dbg->center_q.z, p_dbg->radius_units);
		}
#endif
	}	
public:
	void mark_jump_edges(const Baker *p_baker,
			Baker::NavMeshData &r_mesh,
			i32 p_max_jump_height,
			i32 p_max_drop_height,
			i32 p_min_jump_height,
			i32 p_max_jump_dist,
			i32 p_max_drop_accept_dist,
			i32 p_split_margin,
			i32 p_voxel_size_units,
			u32 p_max_verts_per_poly = 6,
			u32 p_min_sin_sq_q30 = 1074U,
			i32 p_max_y_deviation = 1,
			const Math::U128 &p_min_normal_len_sq = Math::U128(0, 0),
			i32 p_min_edge_len = 1,
			i32 p_min_altitude = 1,
			i32 p_fallback_y_dev = 1,
			i32 p_min_collapse_len = 1) const;
	
	void remove_t_junctions(Baker::NavMeshData &r_mesh, i32 p_xz_eps = 1, i32 p_y_eps = 1,
			i32 p_tile_origin_x = 0, i32 p_tile_origin_z = 0,
			i32 p_tile_width = 0, i32 p_offseam_y_eps = -1) const;	
	
	void enforce_strict_convexity(Baker::NavMeshData &r_mesh, u32 p_min_sin_sq_q30 = 1074U,
			i32 p_min_edge_len = 1, i32 p_min_altitude = 1) const;
	void clean_small_polys(Baker::NavMeshData &r_mesh,
			u32 p_max_verts_per_poly = 6,
			const Math::U128 &p_min_normal_len_sq = Math::U128(0, 0),
			i32 p_max_y_deviation = 1,
			u32 p_min_sin_sq_q30 = 1074U,
			i32 p_min_edge_len = 1,
			i32 p_min_altitude = 1,
			i32 p_fallback_y_dev = 1,
			i32 p_min_collapse_len = 1) const;
	void cap_poly_vertices(Baker::NavMeshData &r_mesh, u32 p_max_verts_per_poly = 6,
			u32 p_min_sin_sq_q30 = 1074U, i32 p_min_edge_len = 1, i32 p_min_altitude = 1) const;

#ifdef NP_DEV_ENABLED
	static bool validate_mesh(const Baker::NavMeshData &p_mesh, const char *p_stage,
			bool p_require_strict_convex,
			i32 p_min_edge_len = -1,
			i32 p_min_altitude = -1,
			u32 p_min_sin_sq_q30 = 1074U);
	void debug_dump_near(const Baker::NavMeshData &p_mesh, const char *p_stage,
			i32 p_cx, i32 p_cz, i32 p_radius) const;
#endif
	
	
	void process(Baker::NavMeshData &r_mesh, u32 p_max_verts_per_poly,
			i32 p_xz_eps, i32 p_y_eps,
			u32 p_min_sin_sq_q30, i32 p_max_y_deviation,
			const Math::U128 &p_min_normal_len_sq,
			i32 p_min_edge_len, i32 p_min_altitude,
			i32 p_fallback_y_dev, i32 p_min_collapse_len,
			i32 p_tile_origin_x = 0, i32 p_tile_origin_z = 0,
			i32 p_tile_width = 0, i32 p_offseam_y_eps = -1,
			const Baker::DebugProbe *p_dbg = nullptr) const {
#ifdef NP_DEV_ENABLED
		validate_mesh(r_mesh, "after_bake_tiles", false, p_min_edge_len, p_min_altitude, p_min_sin_sq_q30);
#endif
		_dbg_dump(r_mesh, "pre_pp", p_dbg);
		
		remove_t_junctions(r_mesh, p_xz_eps, p_y_eps,
				p_tile_origin_x, p_tile_origin_z, p_tile_width, p_offseam_y_eps);
#ifdef NP_DEV_ENABLED
		validate_mesh(r_mesh, "after_t_junctions", false, p_min_edge_len, p_min_altitude, p_min_sin_sq_q30);
#endif
		_dbg_dump(r_mesh, "after_t_junctions", p_dbg);
		
		enforce_strict_convexity(r_mesh, p_min_sin_sq_q30, p_min_edge_len, p_min_altitude);
#ifdef NP_DEV_ENABLED
		validate_mesh(r_mesh, "after_strict_convex", true, p_min_edge_len, p_min_altitude, p_min_sin_sq_q30);
#endif
		_dbg_dump(r_mesh, "after_strict_convex", p_dbg);
		
		cap_poly_vertices(r_mesh, p_max_verts_per_poly, p_min_sin_sq_q30, p_min_edge_len, p_min_altitude);
#ifdef NP_DEV_ENABLED
		validate_mesh(r_mesh, "after_cap_verts", true, p_min_edge_len, p_min_altitude, p_min_sin_sq_q30);
#endif
		_dbg_dump(r_mesh, "after_cap_verts", p_dbg);
		
		clean_small_polys(r_mesh, p_max_verts_per_poly, p_min_normal_len_sq, p_max_y_deviation,
				p_min_sin_sq_q30, p_min_edge_len, p_min_altitude, p_fallback_y_dev, p_min_collapse_len);
#ifdef NP_DEV_ENABLED
		validate_mesh(r_mesh, "after_clean_small_polys", true, p_min_edge_len, p_min_altitude, p_min_sin_sq_q30);
#endif
		_dbg_dump(r_mesh, "post_pp", p_dbg);
	}	
	
	
};

} // namespace NavPhysics
