// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_baker.h"

namespace NavPhysics {

class PostProcess {
	struct OpenVert {
		u32 v_idx = 0;
		freal x = 0;
		bool operator<(const OpenVert &p_o) const {
			return x < p_o.x;
		}
	};

	struct SplitVert {
		u32 v_idx = 0;
		freal t = 0;
		bool operator<(const SplitVert &p_o) const {
			return t < p_o.t;
		}
	};

	u64 _make_edge_key(u32 p_a, u32 p_b) const;
	freal _cross_xz(const FPoint3 &p_a, const FPoint3 &p_b, const FPoint3 &p_c) const;
	bool _segments_intersect_xz(const FPoint3 &p_a, const FPoint3 &p_b, const FPoint3 &p_c, const FPoint3 &p_d) const;
	bool _in_cone_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts, freal p_sign, u32 p_i, u32 p_j) const;
	freal _subpoly_area2_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts, u32 p_start_idx, u32 p_end_idx) const;
	bool _is_diagonal_valid_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts, freal p_sign, u32 p_i, u32 p_j) const;

	void _calc_poly_metrics_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts,
			bool &r_dup_vert, freal &r_newell_len_sq, freal &r_area2,
			freal &r_min_edge, freal &r_altitude, freal &r_min_sin) const;
	bool _is_poly_coplanar_y(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts,
			freal p_max_y_deviation) const;
	bool _is_poly_valid_strict(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts,
			freal p_max_y_deviation, freal p_min_edge_len, freal p_min_altitude, freal p_min_sin_angle) const;
	bool _diagonal_preserves_quality_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts,
			u32 p_i, u32 p_j, freal p_min_edge_len, freal p_min_altitude, freal p_min_sin_angle) const;

	void _unpack_polys(const Baker::NavMeshData &p_mesh, Vector<Vector<Baker::NavPolyVert>> &r_polys) const;
	void _pack_polys(const Vector<Vector<Baker::NavPolyVert>> &p_polys, Baker::NavMeshData &r_mesh) const;
	void _split_poly_diagonal(const Vector<Baker::NavPolyVert> &p_poly, u32 p_lo, u32 p_hi,
			Vector<Baker::NavPolyVert> &r_sub1, Vector<Baker::NavPolyVert> &r_sub2) const;
	void _emit_poly(const Vector<Baker::NavPolyVert> &p_poly,
			Vector<Baker::NavPolyVert> &r_out_verts, Vector<Baker::NavPoly> &r_out_polys) const;

public:
	void mark_jump_up_edges(Baker::NavMeshData &r_mesh,
			freal p_max_jump_height,
			freal p_min_jump_height,
			freal p_max_xz_dist,
			freal p_split_margin,
			freal p_voxel_cell_size,
			u32 p_max_verts_per_poly = 6) const;
	void remove_t_junctions(Baker::NavMeshData &r_mesh, freal p_xz_eps = 1e-3, freal p_y_eps = 0.05) const;
	void enforce_strict_convexity(Baker::NavMeshData &r_mesh, freal p_min_sin_angle = 1e-3,
			freal p_min_edge_len = 1e-3, freal p_min_altitude = 1e-3) const;
	void clean_small_polys(Baker::NavMeshData &r_mesh,
			u32 p_max_verts_per_poly = 6,
			freal p_min_normal_len_sq = 1e-4,
			freal p_max_y_deviation = 0.20,
			freal p_min_sin_angle = 1e-3,
			freal p_min_edge_len = 1e-3,
			freal p_min_altitude = 1e-3) const;
	void cap_poly_vertices(Baker::NavMeshData &r_mesh, u32 p_max_verts_per_poly = 6,
			freal p_min_sin_angle = 1e-3, freal p_min_edge_len = 1e-3, freal p_min_altitude = 1e-3) const;

#ifdef NP_DEV_ENABLED
	static bool validate_mesh(const Baker::NavMeshData &p_mesh, const char *p_stage,
			bool p_require_strict_convex,
			freal p_min_edge_len = 1e-3,
			freal p_min_altitude = 1e-3,
			freal p_min_sin_angle = 1e-3);
	void debug_dump_near(const Baker::NavMeshData &p_mesh, const char *p_stage,
			freal p_cx, freal p_cz, freal p_radius) const;
#endif

	void process(Baker::NavMeshData &r_mesh, u32 p_max_verts_per_poly = 6, freal p_xz_eps = 1e-3, freal p_y_eps = 0.05,
			freal p_min_sin_angle = 1e-3, freal p_max_y_deviation = 0.20, freal p_min_normal_len_sq = 1e-4,
			freal p_min_edge_len = 1e-3, freal p_min_altitude = 1e-3) const {
#ifdef NP_DEV_ENABLED
		//debug_dump_near(r_mesh, "after_bake_tiles", 10.8, -6.0, 1.5);
		validate_mesh(r_mesh, "after_bake_tiles", false, p_min_edge_len, p_min_altitude, p_min_sin_angle);
#endif

		remove_t_junctions(r_mesh, p_xz_eps, p_y_eps);
#ifdef NP_DEV_ENABLED
		//debug_dump_near(r_mesh, "after_t_junctions", 10.8, -6.0, 1.5);
		validate_mesh(r_mesh, "after_t_junctions", false, p_min_edge_len, p_min_altitude, p_min_sin_angle); // allow collinear here, catch reflex/slivers
#endif

		enforce_strict_convexity(r_mesh, p_min_sin_angle, p_min_edge_len, p_min_altitude);
#ifdef NP_DEV_ENABLED
		//debug_dump_near(r_mesh, "after_strict_convex", 10.8, -6.0, 1.5);
		validate_mesh(r_mesh, "after_strict_convex", true, p_min_edge_len, p_min_altitude, p_min_sin_angle);
#endif

		cap_poly_vertices(r_mesh, p_max_verts_per_poly, p_min_sin_angle, p_min_edge_len, p_min_altitude);
#ifdef NP_DEV_ENABLED
		//debug_dump_near(r_mesh, "after_cap_vertices", 10.8, -6.0, 1.5);
		validate_mesh(r_mesh, "after_cap_verts", true, p_min_edge_len, p_min_altitude, p_min_sin_angle);
#endif

		clean_small_polys(r_mesh, p_max_verts_per_poly, p_min_normal_len_sq, p_max_y_deviation,
				p_min_sin_angle, p_min_edge_len, p_min_altitude);
#ifdef NP_DEV_ENABLED
		validate_mesh(r_mesh, "after_clean_small_polys", true, p_min_edge_len, p_min_altitude, p_min_sin_angle);
#endif
	}
};

} // namespace NavPhysics
