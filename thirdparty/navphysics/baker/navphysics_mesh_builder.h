// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_baker.h"
#include <unordered_map>

namespace NavPhysics {

class MeshBuilder {
public:
	struct Tri {
		u32 v[3];
	};

	struct WeldKey {
		i32 x = 0, y = 0, z = 0;
		bool operator==(const WeldKey &o) const { return x == o.x && y == o.y && z == o.z; }
	};

	struct WeldKeyHash {
		size_t operator()(const WeldKey &k) const {
			return (static_cast<size_t>(k.x) * 73856093u) ^
					(static_cast<size_t>(k.y) * 19349663u) ^
					(static_cast<size_t>(k.z) * 83492791u);
		}
	};

	using WeldMap = std::unordered_map<WeldKey, u32, WeldKeyHash>;

	void simplify_contour(Baker::RegionContour &r_contour, i32 p_tile_w,
			i32 p_max_error_units, i32 p_max_y_deviation_units, i32 p_max_edge_len_units) const;

	void build_tile_polygons(const Vector<Baker::RegionContour> &p_contours,
			Baker::NavMeshData &r_out_mesh,
			WeldMap &r_weld_map,
			i32 p_tile_core_origin_x, i32 p_tile_core_origin_z,
			u32 p_max_verts_per_poly, i32 p_max_y_deviation_units,
			u32 p_min_sin_sq_q30) const;

private:
	void _point_segment_error_xz_y(const Baker::ContourVert &p, const Baker::ContourVert &a, const Baker::ContourVert &b,
			u64 max_err_sq, u64 max_y_dev, bool &r_exceeds, u64 &r_xz_dist_sq_q12, u64 &r_y_err_q6) const;

	bool _tri_quality_xz(const IPoint3 &a, const IPoint3 &b, const IPoint3 &c, i64 sign,
			i64 &r_area2, u64 &r_wlen1_sq, u64 &r_wlen2_sq) const;
	bool _point_in_tri_xz(const IPoint3 &p, const IPoint3 &a, const IPoint3 &b, const IPoint3 &c, i64 sign) const;
	void _triangulate_contour(const Vector<IPoint3> &verts, Vector<Tri> &out_tris) const;
	void _flip_edges_delaunay(const Vector<IPoint3> &verts, Vector<Tri> &tris, i32 max_y_deviation_units) const;
	bool _is_poly_convex_xz(const Vector<u32> &poly, const Vector<IPoint3> &verts, u32 min_sin_sq_q30) const;
	bool _is_poly_coplanar(const Vector<u32> &poly, const Vector<IPoint3> &verts, i32 max_y_deviation_units) const;
	void _merge_tris_to_convex_polys(const Vector<IPoint3> &verts, const Vector<Tri> &tris,
			u32 max_verts_per_poly, i32 max_y_deviation_units, u32 min_sin_sq_q30,
			Vector<Vector<u32>> &out_polys) const;
	u32 _get_or_add_welded_vertex(Baker::NavMeshData &mesh, WeldMap &weld_map,
			const IPoint3 &pt) const;
};

} // namespace NavPhysics
