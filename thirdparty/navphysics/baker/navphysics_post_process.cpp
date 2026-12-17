// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#include "navphysics_post_process.h"
#include "navphysics_jump_links.h"

#include <cmath>

namespace NavPhysics {

static inline const u32 *_poly_vert_indices(const Vector<Baker::NavPolyVert> &p_poly,
		u32 (&p_stack)[64], Vector<u32> &r_heap) {
	const u32 m = p_poly.size();
	if (m <= 64) {
		for (u32 i = 0; i < m; ++i) {
			p_stack[i] = p_poly[i].vert;
		}
		return p_stack;
	}
	r_heap.resize(m);
	for (u32 i = 0; i < m; ++i) {
		r_heap[i] = p_poly[i].vert;
	}
	return r_heap.ptr();
}

static inline i64 _round_div_s128_i64(i64 p_a, i64 p_b, u64 p_den) {
	if (p_a == 0 || p_b == 0) {
		return 0;
	}
	const bool neg = (p_a < 0) != (p_b < 0);
	const Math::U128 prod = Math::U128::mul_u64(Math::uabs64(p_a), Math::uabs64(p_b));
	const Math::U128 rounded = prod + Math::U128::from_u64(p_den >> 1);
	const u64 q = Math::_div_u128_u64(rounded, p_den);
	return neg ? -static_cast<i64>(q) : static_cast<i64>(q);
}

#ifdef NP_DEV_ENABLED

bool PostProcess::validate_mesh(const Baker::NavMeshData &p_mesh, const char *p_stage,
		bool p_require_strict_convex, i32 p_min_edge_len, i32 p_min_altitude, u32 p_min_sin_sq_q30) {
	const f64 q_scale = (p_mesh.bound.quantize_scale > 0.0) ? p_mesh.bound.quantize_scale : 1.0;
	const i32 min_edge_len = (p_min_edge_len >= 0) ? p_min_edge_len : MAX(1, static_cast<i32>(std::llround(1e-3 * q_scale)));
	const i32 min_altitude = (p_min_altitude >= 0) ? p_min_altitude : MAX(1, static_cast<i32>(std::llround(1e-3 * q_scale)));
	const u64 min_edge_sq = static_cast<u64>(min_edge_len) * static_cast<u64>(min_edge_len);
	const u64 min_alt_sq = static_cast<u64>(min_altitude) * static_cast<u64>(min_altitude);

	const f64 newell_len_world = std::sqrt(Math::NP_NEWELL_NORMAL_THRESHOLD);
	const u64 newell_len_units = static_cast<u64>(MAX(1LL, static_cast<i64>(std::llround(newell_len_world * q_scale * q_scale))));
	const Math::U128 min_newell_sq = Math::U128::mul_u64(newell_len_units, newell_len_units);

	u32 bad_count = 0;
	u32 stack_idx[64];
	Vector<u32> heap_idx;

	for (u32 p = 0; p < p_mesh.polys.size(); ++p) {
		const Baker::NavPoly &poly = p_mesh.polys[p];
		const u32 m = poly.num_indices;
		if (m < 3) {
			log(String("[Validate:") + p_stage + "] poly " + p + " has < 3 verts (" + m + ")");
			bad_count++;
			continue;
		}

		const u32 *idx_ptr = nullptr;
		if (m <= 64) {
			for (u32 i = 0; i < m; ++i) {
				stack_idx[i] = p_mesh.poly_verts[poly.first_index + i].vert;
			}
			idx_ptr = stack_idx;
		} else {
			heap_idx.resize(m);
			for (u32 i = 0; i < m; ++i) {
				heap_idx[i] = p_mesh.poly_verts[poly.first_index + i].vert;
			}
			idx_ptr = heap_idx.ptr();
		}

		PolyGeom::MetricsXZ metrics;
		PolyGeom::calc_poly_metrics_xz(p_mesh.vertices.ptr(), idx_ptr, m, metrics);

		if (!PolyGeom::check_metrics_quality(metrics, p_require_strict_convex,
					min_edge_sq, min_alt_sq, false, p_min_sin_sq_q30)) {
			if (bad_count < 10) {
				const IPoint3 &p0 = p_mesh.vertices[idx_ptr[0]];
				const u64 min_edge = Math::isqrt64(metrics.min_edge_sq);
				const u64 max_edge = Math::isqrt64(metrics.max_edge_sq);
				const i64 alt = (max_edge > 0) ? (metrics.area2 / static_cast<i64>(max_edge)) : 0;
				log(String("[Validate:") + p_stage + "] bad poly " + p +
						" verts=" + m +
						" dup=" + (metrics.dup_vert ? 1 : 0) +
						" area2=" + static_cast<i32>(CLAMP(metrics.area2, static_cast<i64>(INT32_MIN), static_cast<i64>(INT32_MAX))) +
						" min_edge=" + static_cast<u32>(MIN(min_edge, static_cast<u64>(UINT32_MAX))) +
						" alt=" + static_cast<i32>(CLAMP(alt, static_cast<i64>(INT32_MIN), static_cast<i64>(INT32_MAX))) +
						" near=(" + p0.x + "," + p0.y + "," + p0.z + ")");
			}
			bad_count++;
		}

		if (metrics.newell_len_sq <= min_newell_sq) {
			log(String("[Validate:") + p_stage + "] poly " + p + " failed newell check (" + m + ")");
			bad_count++;
		}
	}

	log(String("[Validate:") + p_stage + "] TOTAL polys : " + p_mesh.polys.size() + ", TOTAL bad polys: " + bad_count);
	return bad_count == 0;
}

void PostProcess::debug_dump_near(const Baker::NavMeshData &p_mesh, const char *p_stage,
		i32 p_cx, i32 p_cz, i32 p_radius) const {
	const u64 r_sq = static_cast<u64>(p_radius) * static_cast<u64>(p_radius);

	std::unordered_map<u64, u8> directed_edges;
	directed_edges.reserve(p_mesh.poly_verts.size());
	for (u32 p = 0; p < p_mesh.polys.size(); ++p) {
		const Baker::NavPoly &poly = p_mesh.polys[p];
		for (u32 k = 0; k < poly.num_indices; ++k) {
			const u32 u = p_mesh.poly_verts[poly.first_index + k].vert;
			const u32 v = p_mesh.poly_verts[poly.first_index + ((k + 1) % poly.num_indices)].vert;
			directed_edges[_make_edge_key(u, v)] = 1;
		}
	}

	log(String("=== [Dump:") + p_stage + "] near (" + p_cx + "," + p_cz + ") ===");

	for (u32 p = 0; p < p_mesh.polys.size(); ++p) {
		const Baker::NavPoly &poly = p_mesh.polys[p];
		bool near = false;
		for (u32 k = 0; k < poly.num_indices; ++k) {
			const IPoint3 &v = p_mesh.vertices[p_mesh.poly_verts[poly.first_index + k].vert];
			const i64 dx = static_cast<i64>(v.x) - p_cx;
			const i64 dz = static_cast<i64>(v.z) - p_cz;
			if (static_cast<u64>(dx * dx) + static_cast<u64>(dz * dz) <= r_sq) {
				near = true;
				break;
			}
		}
		if (!near) {
			continue;
		}

		String s = String("  poly ") + p + " (" + poly.num_indices + "): ";
		for (u32 k = 0; k < poly.num_indices; ++k) {
			const u32 vi = p_mesh.poly_verts[poly.first_index + k].vert;
			const u32 vj = p_mesh.poly_verts[poly.first_index + ((k + 1) % poly.num_indices)].vert;
			const IPoint3 &v = p_mesh.vertices[vi];
			const bool open = (directed_edges.count(_make_edge_key(vj, vi)) == 0);
			s += String("[") + vi + ":(" + v.x + "," + v.y + "," + v.z + ")" + (open ? " OPEN" : "") + "] ";
		}
		log(s);
	}
}

#endif

void PostProcess::_calc_poly_metrics_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<IPoint3> &p_verts,
		PolyGeom::MetricsXZ &r_metrics) const {
	u32 stack_idx[64];
	Vector<u32> heap_idx;
	const u32 *idx_ptr = _poly_vert_indices(p_poly, stack_idx, heap_idx);
	PolyGeom::calc_poly_metrics_xz(p_verts.ptr(), idx_ptr, p_poly.size(), r_metrics);
}

bool PostProcess::_is_poly_coplanar_y(const Vector<Baker::NavPolyVert> &p_poly, const Vector<IPoint3> &p_verts,
		u64 p_max_y_deviation) const {
	u32 stack_idx[64];
	Vector<u32> heap_idx;
	const u32 *idx_ptr = _poly_vert_indices(p_poly, stack_idx, heap_idx);
	return PolyGeom::is_poly_coplanar_y(p_verts.ptr(), idx_ptr, p_poly.size(), p_max_y_deviation);
}

bool PostProcess::_is_poly_valid_strict(const Vector<Baker::NavPolyVert> &p_poly, const Vector<IPoint3> &p_verts,
		u64 p_max_y_deviation, u64 p_min_edge_sq, u64 p_min_alt_sq, u32 p_min_sin_sq_q30) const {
	u32 stack_idx[64];
	Vector<u32> heap_idx;
	const u32 *idx_ptr = _poly_vert_indices(p_poly, stack_idx, heap_idx);
	PolyGeom::MetricsXZ metrics;
	PolyGeom::calc_poly_metrics_xz(p_verts.ptr(), idx_ptr, p_poly.size(), metrics);
	if (!PolyGeom::check_metrics_quality(metrics, true, p_min_edge_sq, p_min_alt_sq, false, p_min_sin_sq_q30)) {
		return false;
	}
	return PolyGeom::is_poly_coplanar_y(p_verts.ptr(), idx_ptr, p_poly.size(), p_max_y_deviation);
}

bool PostProcess::_diagonal_preserves_quality_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<IPoint3> &p_verts,
		u32 p_i, u32 p_j, u64 p_min_edge_sq, u64 p_min_alt_sq, u32 p_min_sin_sq_q30) const {
	const u32 lo = MIN(p_i, p_j);
	const u32 hi = MAX(p_i, p_j);
	Vector<Baker::NavPolyVert> sub1, sub2;
	_split_poly_diagonal(p_poly, lo, hi, sub1, sub2);

	PolyGeom::MetricsXZ m1, m2;
	_calc_poly_metrics_xz(sub1, p_verts, m1);
	if (!PolyGeom::check_metrics_quality(m1, true, p_min_edge_sq, p_min_alt_sq, false, p_min_sin_sq_q30)) {
		return false;
	}
	_calc_poly_metrics_xz(sub2, p_verts, m2);
	if (!PolyGeom::check_metrics_quality(m2, true, p_min_edge_sq, p_min_alt_sq, false, p_min_sin_sq_q30)) {
		return false;
	}
	return true;
}

void PostProcess::_unpack_polys(const Baker::NavMeshData &p_mesh, Vector<Vector<Baker::NavPolyVert>> &r_polys) const {
	r_polys.resize(p_mesh.polys.size());
	for (u32 p = 0; p < p_mesh.polys.size(); ++p) {
		const Baker::NavPoly &np = p_mesh.polys[p];
		r_polys[p].resize(np.num_indices);
		for (u32 k = 0; k < np.num_indices; ++k) {
			r_polys[p][k] = p_mesh.poly_verts[np.first_index + k];
		}
	}
}

void PostProcess::_pack_polys(const Vector<Vector<Baker::NavPolyVert>> &p_polys, Baker::NavMeshData &r_mesh) const {
	Vector<Baker::NavPolyVert> new_poly_verts;
	Vector<Baker::NavPoly> new_polys;
	for (u32 p = 0; p < p_polys.size(); ++p) {
		_emit_poly(p_polys[p], new_poly_verts, new_polys);
	}
	r_mesh.poly_verts = new_poly_verts;
	r_mesh.polys = new_polys;
}

void PostProcess::_split_poly_diagonal(const Vector<Baker::NavPolyVert> &p_poly, u32 p_lo, u32 p_hi,
		Vector<Baker::NavPolyVert> &r_sub1, Vector<Baker::NavPolyVert> &r_sub2) const {
	const u32 m = p_poly.size();

	r_sub1.clear();
	for (u32 k = p_lo; k <= p_hi; ++k) {
		Baker::NavPolyVert pv = p_poly[k];
		if (k == p_hi) {
			pv.edge_flags = Baker::EDGE_NONE; // Internal split diagonal
		}
		r_sub1.push_back(pv);
	}

	r_sub2.clear();
	for (u32 k = p_hi; k < m; ++k) {
		r_sub2.push_back(p_poly[k]);
	}
	for (u32 k = 0; k <= p_lo; ++k) {
		Baker::NavPolyVert pv = p_poly[k];
		if (k == p_lo) {
			pv.edge_flags = Baker::EDGE_NONE; // Internal split diagonal
		}
		r_sub2.push_back(pv);
	}
}

void PostProcess::_emit_poly(const Vector<Baker::NavPolyVert> &p_poly,
		Vector<Baker::NavPolyVert> &r_out_verts, Vector<Baker::NavPoly> &r_out_polys) const {
	Baker::NavPoly out_poly;
	out_poly.first_index = r_out_verts.size();
	out_poly.num_indices = p_poly.size();
	for (u32 k = 0; k < p_poly.size(); ++k) {
		r_out_verts.push_back(p_poly[k]);
	}
	r_out_polys.push_back(out_poly);
}

u64 PostProcess::_make_edge_key(u32 p_a, u32 p_b) const {
	return (static_cast<u64>(p_a) << 32) | static_cast<u64>(p_b);
}

void PostProcess::mark_jump_edges(const Baker *p_baker,
		Baker::NavMeshData &r_mesh,
		i32 p_max_jump_height,
		i32 p_max_drop_height,
		i32 p_min_jump_height,
		i32 p_max_jump_dist,
		i32 p_max_drop_accept_dist,
		i32 p_split_margin,
		i32 p_voxel_size_units,
		u32 p_max_verts_per_poly,
		u32 p_min_sin_sq_q30,
		i32 p_max_y_deviation,
		const Math::U128 &p_min_normal_len_sq,
		i32 p_min_edge_len,
		i32 p_min_altitude,
		i32 p_fallback_y_dev,
		i32 p_min_collapse_len) const {
	const i32 search_xz_dist = MAX(p_max_jump_dist, p_max_drop_accept_dist);
	if (search_xz_dist <= 0 || r_mesh.polys.is_empty() || r_mesh.vertices.is_empty()) {
		return;
	}

	// 1. Build directed edge set and clear any flags on internal / tile-seam edges.
	std::unordered_map<u64, u8> directed_edges;
	directed_edges.reserve(r_mesh.poly_verts.size());
	for (u32 p = 0; p < r_mesh.polys.size(); ++p) {
		const Baker::NavPoly &poly = r_mesh.polys[p];
		for (u32 k = 0; k < poly.num_indices; ++k) {
			const u32 u = r_mesh.poly_verts[poly.first_index + k].vert;
			const u32 v = r_mesh.poly_verts[poly.first_index + ((k + 1) % poly.num_indices)].vert;
			directed_edges[_make_edge_key(u, v)] = 1;
		}
	}

	struct BoundaryEdge {
		u32 poly_idx = 0;
		u32 edge_idx = 0;
		IPoint3 a;
		IPoint3 b;
		i64 dx = 0, dz = 0; // Tangent A -> B in XZ
		i64 nx = 0, nz = 0; // Outward normal in XZ (CW poly => (dz, -dx))
		u64 len_sq = 0;
		u64 len = 0;
		bool is_jump_down = false;
	};

	Vector<BoundaryEdge> boundary_edges;
	i32 be_min_x = INT32_MAX, be_max_x = INT32_MIN;
	i32 be_min_z = INT32_MAX, be_max_z = INT32_MIN;

	for (u32 p = 0; p < r_mesh.polys.size(); ++p) {
		const Baker::NavPoly &poly = r_mesh.polys[p];
		for (u32 k = 0; k < poly.num_indices; ++k) {
			const u32 idx_pos = poly.first_index + k;
			const u32 u = r_mesh.poly_verts[idx_pos].vert;
			const u32 v = r_mesh.poly_verts[poly.first_index + ((k + 1) % poly.num_indices)].vert;
			if (directed_edges.count(_make_edge_key(v, u)) != 0) {
				r_mesh.poly_verts[idx_pos].edge_flags = Baker::EDGE_NONE;
				continue;
			}

			const IPoint3 &A = r_mesh.vertices[u];
			const IPoint3 &B = r_mesh.vertices[v];
			const i64 dx = static_cast<i64>(B.x) - A.x;
			const i64 dz = static_cast<i64>(B.z) - A.z;
			const u64 len_sq = static_cast<u64>(dx * dx) + static_cast<u64>(dz * dz);
			if (len_sq == 0) {
				continue;
			}

			BoundaryEdge be;
			be.poly_idx = p;
			be.edge_idx = k;
			be.a = A;
			be.b = B;
			be.dx = dx;
			be.dz = dz;
			be.nx = dz;
			be.nz = -dx;
			be.len_sq = len_sq;
			be.len = Math::isqrt64(len_sq);
			be.is_jump_down = (r_mesh.poly_verts[idx_pos].edge_flags & Baker::EDGE_JUMP_DOWN) != 0;

			boundary_edges.push_back(be);

			be_min_x = MIN(be_min_x, MIN(A.x, B.x));
			be_max_x = MAX(be_max_x, MAX(A.x, B.x));
			be_min_z = MIN(be_min_z, MIN(A.z, B.z));
			be_max_z = MAX(be_max_z, MAX(A.z, B.z));
		}
	}

	if (boundary_edges.size() < 2) {
		return;
	}

	constexpr i32 GRID_DIM = 64;
	const i64 span_x = MAX(static_cast<i64>(1), static_cast<i64>(be_max_x) - be_min_x + 1);
	const i64 span_z = MAX(static_cast<i64>(1), static_cast<i64>(be_max_z) - be_min_z + 1);
	const i64 cell_x = MAX(static_cast<i64>(1), (span_x + GRID_DIM - 1) / GRID_DIM);
	const i64 cell_z = MAX(static_cast<i64>(1), (span_z + GRID_DIM - 1) / GRID_DIM);

	auto to_cell_x = [&](i64 x) -> i32 {
		return CLAMP(static_cast<i32>((x - be_min_x) / cell_x), 0, GRID_DIM - 1);
	};
	auto to_cell_z = [&](i64 z) -> i32 {
		return CLAMP(static_cast<i32>((z - be_min_z) / cell_z), 0, GRID_DIM - 1);
	};

	Vector<Vector<u32>> be_grid;
	be_grid.resize(GRID_DIM * GRID_DIM);
	for (u32 i = 0; i < boundary_edges.size(); ++i) {
		const BoundaryEdge &be = boundary_edges[i];
		const i32 gx0 = to_cell_x(MIN(be.a.x, be.b.x));
		const i32 gx1 = to_cell_x(MAX(be.a.x, be.b.x));
		const i32 gz0 = to_cell_z(MIN(be.a.z, be.b.z));
		const i32 gz1 = to_cell_z(MAX(be.a.z, be.b.z));
		for (i32 gz = gz0; gz <= gz1; ++gz) {
			for (i32 gx = gx0; gx <= gx1; ++gx) {
				be_grid[gz * GRID_DIM + gx].push_back(i);
			}
		}
	}

	Vector<Vector<Baker::NavPolyVert>> polys;
	_unpack_polys(r_mesh, polys);

	Vector<Vector<u32>> poly_bes;
	poly_bes.resize(polys.size());
	for (u32 bi = 0; bi < boundary_edges.size(); ++bi) {
		poly_bes[boundary_edges[bi].poly_idx].push_back(bi);
	}

	auto compute_split_pt = [&](u32 p_poly, u32 p_edge, u64 p_num, u64 p_den, IPoint3 &r_u, IPoint3 &r_v) -> IPoint3 {
		const Vector<Baker::NavPolyVert> &poly = polys[p_poly];
		r_u = r_mesh.vertices[poly[p_edge].vert];
		r_v = r_mesh.vertices[poly[(p_edge + 1) % poly.size()].vert];
		return IPoint3(
				r_u.x + static_cast<i32>(_round_div_s128_i64(static_cast<i64>(p_num), static_cast<i64>(r_v.x) - r_u.x, p_den)),
				r_u.y + static_cast<i32>(_round_div_s128_i64(static_cast<i64>(p_num), static_cast<i64>(r_v.y) - r_u.y, p_den)),
				r_u.z + static_cast<i32>(_round_div_s128_i64(static_cast<i64>(p_num), static_cast<i64>(r_v.z) - r_u.z, p_den)));
	};

	// Splits edge `edge_k` of `polys[p_idx]` at rational parameter `t_num / t_den` in (0, 1).
	auto split_poly_edge = [&](u32 p_idx, u32 edge_k, u64 t_num, u64 t_den, u32 &out_prefix_edge_k, u32 &out_suffix_poly) {
		const Vector<Baker::NavPolyVert> &poly = polys[p_idx];
		const u32 m = poly.size();
		const u32 k_next = (edge_k + 1) % m;
		const u32 u = poly[edge_k].vert;
		const u8 orig_flag = poly[edge_k].edge_flags;

		IPoint3 A, B;
		const IPoint3 mid_pt = compute_split_pt(p_idx, edge_k, t_num, t_den, A, B);
		const u32 mid_idx = r_mesh.vertices.size();
		r_mesh.vertices.push_back(mid_pt);

		u32 best_opp = (edge_k + (m + 1) / 2) % m;
		bool has_best = false;
		i64 best_worst_cross = 0;
		u64 best_worst_l1 = 0;
		u64 best_worst_l2 = 0;
		Vector<Baker::NavPolyVert> best_prefix, best_suffix;

		for (u32 cand = 0; cand < m; ++cand) {
			if (cand == edge_k || cand == k_next) {
				continue;
			}

			Vector<Baker::NavPolyVert> cand_prefix;
			u32 cur = cand;
			while (cur != edge_k) {
				cand_prefix.push_back(poly[cur]);
				cur = (cur + 1) % m;
			}
			cand_prefix.push_back({ u, orig_flag });
			cand_prefix.push_back({ mid_idx, Baker::EDGE_NONE });

			Vector<Baker::NavPolyVert> cand_suffix;
			cand_suffix.push_back({ mid_idx, orig_flag });
			cur = k_next;
			while (cur != cand) {
				cand_suffix.push_back(poly[cur]);
				cur = (cur + 1) % m;
			}
			cand_suffix.push_back({ poly[cand].vert, Baker::EDGE_NONE });

			PolyGeom::MetricsXZ m1, m2;
			_calc_poly_metrics_xz(cand_prefix, r_mesh.vertices, m1);
			_calc_poly_metrics_xz(cand_suffix, r_mesh.vertices, m2);
			if (m1.dup_vert || m2.dup_vert || m1.has_degenerate_edge || m2.has_degenerate_edge ||
					m1.area2 <= 0 || m2.area2 <= 0) {
				continue;
			}

			const bool use_m1 = Math::compare_sin_turn(
										m1.min_sin_cross, m1.min_sin_len1_sq, m1.min_sin_len2_sq,
										m2.min_sin_cross, m2.min_sin_len1_sq, m2.min_sin_len2_sq) <= 0;
			const i64 wc = use_m1 ? m1.min_sin_cross : m2.min_sin_cross;
			const u64 wl1 = use_m1 ? m1.min_sin_len1_sq : m2.min_sin_len1_sq;
			const u64 wl2 = use_m1 ? m1.min_sin_len2_sq : m2.min_sin_len2_sq;

			if (!has_best || Math::compare_sin_turn(wc, wl1, wl2, best_worst_cross, best_worst_l1, best_worst_l2) > 0) {
				has_best = true;
				best_worst_cross = wc;
				best_worst_l1 = wl1;
				best_worst_l2 = wl2;
				best_opp = cand;
				best_prefix = cand_prefix;
				best_suffix = cand_suffix;
			}
		}

		if (best_prefix.is_empty()) {
			u32 cur = best_opp;
			while (cur != edge_k) {
				best_prefix.push_back(poly[cur]);
				cur = (cur + 1) % m;
			}
			best_prefix.push_back({ u, orig_flag });
			best_prefix.push_back({ mid_idx, Baker::EDGE_NONE });

			best_suffix.push_back({ mid_idx, orig_flag });
			cur = k_next;
			while (cur != best_opp) {
				best_suffix.push_back(poly[cur]);
				cur = (cur + 1) % m;
			}
			best_suffix.push_back({ poly[best_opp].vert, Baker::EDGE_NONE });
		}

		polys[p_idx] = best_prefix;
		out_prefix_edge_k = best_prefix.size() - 2;
		out_suffix_poly = polys.size();
		polys.push_back(best_suffix);

		Vector<u32> new_prefix_bes;
		Vector<u32> new_suffix_bes;
		const Vector<u32> &old_bes = poly_bes[p_idx];
		for (u32 bi_k = 0; bi_k < old_bes.size(); ++bi_k) {
			const u32 be_idx = old_bes[bi_k];
			if (boundary_edges[be_idx].poly_idx != p_idx) {
				continue;
			}
			const u32 orig_k = boundary_edges[be_idx].edge_idx;
			if (orig_k == edge_k) {
				continue;
			}

			bool mapped = false;
			u32 cur = best_opp;
			u32 new_idx = 0;
			while (cur != edge_k) {
				if (cur == orig_k) {
					boundary_edges[be_idx].poly_idx = p_idx;
					boundary_edges[be_idx].edge_idx = new_idx;
					new_prefix_bes.push_back(be_idx);
					mapped = true;
					break;
				}
				cur = (cur + 1) % m;
				new_idx++;
			}
			if (!mapped) {
				cur = k_next;
				new_idx = 1;
				while (cur != best_opp) {
					if (cur == orig_k) {
						boundary_edges[be_idx].poly_idx = out_suffix_poly;
						boundary_edges[be_idx].edge_idx = new_idx;
						new_suffix_bes.push_back(be_idx);
						break;
					}
					cur = (cur + 1) % m;
					new_idx++;
				}
			}
		}
		poly_bes[p_idx] = new_prefix_bes;
		poly_bes.push_back(new_suffix_bes);
	};

	struct Interval {
		u64 d0 = 0;
		u64 d1 = 0;
		u8 flags = 0;
		bool operator<(const Interval &o) const {
			return d0 < o.d0;
		}
	};

	const i64 min_back_dist = -static_cast<i64>(p_voxel_size_units);
	const u64 min_jump_edge_len = static_cast<u64>(MAX(p_voxel_size_units, 1));
	const u64 min_jump_edge_len_sq = min_jump_edge_len * min_jump_edge_len;
	const u64 search_xz_dist_sq = static_cast<u64>(search_xz_dist) * static_cast<u64>(search_xz_dist);
	const u64 max_jump_dist_sq = (p_max_jump_dist > 0) ? (static_cast<u64>(p_max_jump_dist) * static_cast<u64>(p_max_jump_dist)) : 0;
	const u64 max_drop_accept_dist_sq = (p_max_drop_accept_dist > 0) ? (static_cast<u64>(p_max_drop_accept_dist) * static_cast<u64>(p_max_drop_accept_dist)) : 0;
	Vector<Interval> intervals;
	Vector<u32> tested_u;

	for (u32 bi = 0; bi < boundary_edges.size(); ++bi) {
		const BoundaryEdge &L = boundary_edges[bi];
		intervals.clear();
		tested_u.clear();

		const i64 max_band = static_cast<i64>(search_xz_dist) * static_cast<i64>(L.len);
		const i64 min_band = min_back_dist * static_cast<i64>(L.len);

		const i32 gx0 = to_cell_x(static_cast<i64>(MIN(L.a.x, L.b.x)) - search_xz_dist);
		const i32 gx1 = to_cell_x(static_cast<i64>(MAX(L.a.x, L.b.x)) + search_xz_dist);
		const i32 gz0 = to_cell_z(static_cast<i64>(MIN(L.a.z, L.b.z)) - search_xz_dist);
		const i32 gz1 = to_cell_z(static_cast<i64>(MAX(L.a.z, L.b.z)) + search_xz_dist);

		for (i32 gz = gz0; gz <= gz1; ++gz) {
			for (i32 gx = gx0; gx <= gx1; ++gx) {
				const Vector<u32> &cell = be_grid[gz * GRID_DIM + gx];
				for (u32 ci = 0; ci < cell.size(); ++ci) {
					const u32 uj = cell[ci];
					if (uj == bi) {
						continue;
					}

					bool already_tested = false;
					for (u32 ti = 0; ti < tested_u.size(); ++ti) {
						if (tested_u[ti] == uj) {
							already_tested = true;
							break;
						}
					}
					if (already_tested) {
						continue;
					}
					tested_u.push_back(uj);

					const BoundaryEdge &U = boundary_edges[uj];
					if (U.poly_idx == L.poly_idx) {
						continue;
					}

					// 1. Facing check: outward normals point roughly opposite (dot / (|nL|*|nU|) < -0.3).
					const i64 ndot = L.nx * U.nx + L.nz * U.nz;
					if (ndot >= 0) {
						continue;
					}
					const u64 abs_ndot = Math::uabs64(ndot);
					if (Math::mul_cmp_u128(
								Math::U128::mul_u64(abs_ndot, abs_ndot), Math::U128::from_u64(100),
								Math::U128::mul_u64(L.len_sq, U.len_sq), Math::U128::from_u64(9)) <= 0) {
						continue;
					}

					// 2. Clip U (C -> D) to signed-distance band [min_band, max_band] in front of L (in Q30).
					const i64 dC = (static_cast<i64>(U.a.x) - L.a.x) * L.nx + (static_cast<i64>(U.a.z) - L.a.z) * L.nz;
					const i64 dD = (static_cast<i64>(U.b.x) - L.a.x) * L.nx + (static_cast<i64>(U.b.z) - L.a.z) * L.nz;
					i64 t0_q30 = 0;
					i64 t1_q30 = static_cast<i64>(Math::NP_Q30_ONE);

					auto clip_band = [&](i64 d0, i64 d1, i64 bound, bool keep_less) -> bool {
						const bool in0 = keep_less ? (d0 <= bound) : (d0 >= bound);
						const bool in1 = keep_less ? (d1 <= bound) : (d1 >= bound);
						if (!in0 && !in1) {
							return false;
						}
						if (in0 != in1) {
							i64 den = d1 - d0;
							i64 num = bound - d0;
							if (den < 0) {
								den = -den;
								num = -num;
							}
							const Math::U128 num_q30 = Math::U128::mul_u64(Math::uabs64(num), Math::NP_Q30_ONE);
							const i64 t = static_cast<i64>(Math::_div_u128_u64(num_q30 + Math::U128::from_u64(static_cast<u64>(den) >> 1), static_cast<u64>(den)));
							if (in0) {
								t1_q30 = MIN(t1_q30, t);
							} else {
								t0_q30 = MAX(t0_q30, t);
							}
						}
						return t0_q30 <= t1_q30;
					};

					if (!clip_band(dC, dD, max_band, true) || !clip_band(dC, dD, min_band, false)) {
						continue;
					}

					// 3. Project clipped U segment onto L's tangent [0, L.len_sq].
					const i64 u_dx = static_cast<i64>(U.b.x) - U.a.x;
					const i64 u_dy = static_cast<i64>(U.b.y) - U.a.y;
					const i64 u_dz = static_cast<i64>(U.b.z) - U.a.z;

					const IPoint3 C_clip(
							U.a.x + static_cast<i32>(_round_div_s128_i64(t0_q30, u_dx, Math::NP_Q30_ONE)),
							U.a.y + static_cast<i32>(_round_div_s128_i64(t0_q30, u_dy, Math::NP_Q30_ONE)),
							U.a.z + static_cast<i32>(_round_div_s128_i64(t0_q30, u_dz, Math::NP_Q30_ONE)));
					const IPoint3 D_clip(
							U.a.x + static_cast<i32>(_round_div_s128_i64(t1_q30, u_dx, Math::NP_Q30_ONE)),
							U.a.y + static_cast<i32>(_round_div_s128_i64(t1_q30, u_dy, Math::NP_Q30_ONE)),
							U.a.z + static_cast<i32>(_round_div_s128_i64(t1_q30, u_dz, Math::NP_Q30_ONE)));

					const i64 dotC = (static_cast<i64>(C_clip.x) - L.a.x) * L.dx + (static_cast<i64>(C_clip.z) - L.a.z) * L.dz;
					const i64 dotD = (static_cast<i64>(D_clip.x) - L.a.x) * L.dx + (static_cast<i64>(D_clip.z) - L.a.z) * L.dz;

					const i64 raw0 = MIN(dotC, dotD);
					const i64 raw1 = MAX(dotC, dotD);
					if (raw1 <= 0 || raw0 >= static_cast<i64>(L.len_sq)) {
						continue;
					}
					const u64 d0 = static_cast<u64>(MAX(static_cast<i64>(0), raw0));
					const u64 d1 = static_cast<u64>(MIN(static_cast<i64>(L.len_sq), raw1));
					if (d1 <= d0) {
						continue;
					}
					const u64 span_d = d1 - d0;
					if (Math::U128::mul_u64(span_d, span_d) < Math::U128::mul_u64(min_jump_edge_len_sq, L.len_sq)) {
						continue;
					}

					// 4. Multi-sample along [d0, d1] so an obstacle near the midpoint doesn't reject the entire edge.
					const u64 overlap_len = span_d / MAX(L.len, static_cast<u64>(1));
					const u64 step_len = static_cast<u64>(MAX(p_voxel_size_units * 2, p_split_margin));
					const u32 num_samples = static_cast<u32>(CLAMP((overlap_len + step_len - 1) / step_len, static_cast<u64>(1), static_cast<u64>(256)));
					const u64 u_dot_span = static_cast<u64>(raw1 - raw0);

					bool in_run = false;
					u64 run_d0 = 0;
					u64 run_d1 = 0;
					u8 run_flags = 0;

					auto flush_run = [&]() {
						if (!in_run) {
							return;
						}
						const u64 run_span = run_d1 - run_d0;
						if (Math::U128::mul_u64(run_span, run_span) >= Math::U128::mul_u64(min_jump_edge_len_sq, L.len_sq)) {
							intervals.push_back({ run_d0, run_d1, run_flags });
						}
						in_run = false;
					};

					for (u32 si = 0; si < num_samples; ++si) {
						const u64 s0 = d0 + Math::_div_u128_u64(Math::U128::mul_u64(span_d, static_cast<u64>(si)), static_cast<u64>(num_samples));
						const u64 s1 = (si + 1 == num_samples) ? d1 : (d0 + Math::_div_u128_u64(Math::U128::mul_u64(span_d, static_cast<u64>(si + 1)), static_cast<u64>(num_samples)));
						if (s1 <= s0) {
							continue;
						}
						const u64 s_mid = s0 + ((s1 - s0) >> 1);

						const IPoint3 ptL(
								L.a.x + static_cast<i32>(_round_div_s128_i64(static_cast<i64>(s_mid), static_cast<i64>(L.b.x) - L.a.x, L.len_sq)),
								L.a.y + static_cast<i32>(_round_div_s128_i64(static_cast<i64>(s_mid), static_cast<i64>(L.b.y) - L.a.y, L.len_sq)),
								L.a.z + static_cast<i32>(_round_div_s128_i64(static_cast<i64>(s_mid), static_cast<i64>(L.b.z) - L.a.z, L.len_sq)));

						const i64 u_num_s = (dotD >= dotC) ? (static_cast<i64>(s_mid) - dotC) : (dotC - static_cast<i64>(s_mid));
						const u64 u_num = static_cast<u64>(MAX(static_cast<i64>(0), u_num_s));
						const IPoint3 ptU(
								C_clip.x + static_cast<i32>(_round_div_s128_i64(static_cast<i64>(u_num), static_cast<i64>(D_clip.x) - C_clip.x, u_dot_span)),
								C_clip.y + static_cast<i32>(_round_div_s128_i64(static_cast<i64>(u_num), static_cast<i64>(D_clip.y) - C_clip.y, u_dot_span)),
								C_clip.z + static_cast<i32>(_round_div_s128_i64(static_cast<i64>(u_num), static_cast<i64>(D_clip.z) - C_clip.z, u_dot_span)));

						u8 sample_flags = 0;
						const u64 dist_sq = IPoint3::dist_sq_xz(ptL, ptU);
						if (dist_sq <= search_xz_dist_sq) {
							const bool in_jump_dist = (p_max_jump_dist > 0) && (dist_sq <= max_jump_dist_sq);
							const bool in_accept_dist = (p_max_drop_accept_dist > 0) && (dist_sq <= max_drop_accept_dist_sq);
							const i64 dy = static_cast<i64>(ptU.y) - ptL.y;

							if (dy > p_min_jump_height) {
								if (in_accept_dist && U.is_jump_down && (p_max_drop_height <= 0 || dy <= p_max_drop_height)) {
									sample_flags |= Baker::EDGE_JUMP_ACCEPT;
								}
								if (in_jump_dist && p_max_jump_height > 0 && dy <= p_max_jump_height) {
									sample_flags |= Baker::EDGE_JUMP_UP;
								}
							} else if (dy < -p_min_jump_height) {
								if (in_jump_dist && (p_max_drop_height <= 0 || (-dy) <= p_max_drop_height)) {
									sample_flags |= Baker::EDGE_JUMP_CROSS;
								}
							} else if (in_jump_dist) {
								sample_flags |= Baker::EDGE_JUMP_CROSS;
							}
						}

						if (sample_flags != 0 && p_baker != nullptr && !JumpLinks::is_corridor_clear(*p_baker, ptL, ptU)) {
							sample_flags = 0;
						}

						if (sample_flags != 0) {
							if (in_run && sample_flags == run_flags) {
								run_d1 = s1;
							} else {
								flush_run();
								in_run = true;
								run_d0 = s0;
								run_d1 = s1;
								run_flags = sample_flags;
							}
						} else {
							flush_run();
						}
					}
					flush_run();
				}
			}
		}

		if (intervals.is_empty()) {
			continue;
		}

		intervals.sort();
		const u64 merge_gap_d = static_cast<u64>(MAX(0, p_split_margin)) * L.len;
		Vector<Interval> merged;
		merged.push_back(intervals[0]);
		for (u32 i = 1; i < intervals.size(); ++i) {
			Interval &back = merged[merged.size() - 1];
			if (intervals[i].d0 <= back.d1 + merge_gap_d) {
				back.d1 = MAX(back.d1, intervals[i].d1);
				back.flags |= intervals[i].flags;
			} else {
				merged.push_back(intervals[i]);
			}
		}

		// Apply splits from highest d1 down to lowest d0 so prefix tracking stays exact.
		u32 cur_poly = L.poly_idx;
		u32 cur_edge = L.edge_idx;
		u64 scale_d = L.len_sq;

		for (u32 mi = merged.size(); mi > 0; --mi) {
			u64 d0 = merged[mi - 1].d0;
			u64 d1 = merged[mi - 1].d1;

			if (d0 <= merge_gap_d) {
				d0 = 0;
			}
			if (d1 + merge_gap_d >= scale_d) {
				d1 = scale_d;
			}
			if (d1 <= d0) {
				continue;
			}
			const u64 span_d = d1 - d0;
			if (Math::U128::mul_u64(span_d, span_d) < Math::U128::mul_u64(min_jump_edge_len_sq, L.len_sq)) {
				continue;
			}

			u32 jump_poly = cur_poly;
			u32 jump_edge = cur_edge;

			if (d1 < scale_d) {
				IPoint3 ea, eb;
				const IPoint3 mid1 = compute_split_pt(cur_poly, cur_edge, d1, scale_d, ea, eb);
				if (mid1.x == ea.x && mid1.z == ea.z) {
					continue;
				}
				if (!(mid1.x == eb.x && mid1.z == eb.z)) {
					u32 dummy_suffix = 0;
					split_poly_edge(cur_poly, cur_edge, d1, scale_d, cur_edge, dummy_suffix);
					scale_d = d1;
				}
				jump_poly = cur_poly;
				jump_edge = cur_edge;
			}

			if (d0 > 0) {
				IPoint3 ea, eb;
				const IPoint3 mid0 = compute_split_pt(cur_poly, cur_edge, d0, scale_d, ea, eb);
				if (mid0.x == eb.x && mid0.z == eb.z) {
					continue;
				}
				if (!(mid0.x == ea.x && mid0.z == ea.z)) {
					u32 suffix_poly = 0;
					split_poly_edge(cur_poly, cur_edge, d0, scale_d, cur_edge, suffix_poly);
					scale_d = d0;
					jump_poly = suffix_poly;
					jump_edge = 0;
				}
			}

			polys[jump_poly][jump_edge].edge_flags |= merged[mi - 1].flags;
		}
	}

	_pack_polys(polys, r_mesh);

	enforce_strict_convexity(r_mesh, p_min_sin_sq_q30, p_min_edge_len, p_min_altitude);
	if (p_max_verts_per_poly >= 3) {
		cap_poly_vertices(r_mesh, p_max_verts_per_poly, p_min_sin_sq_q30, p_min_edge_len, p_min_altitude);
	}
	clean_small_polys(r_mesh, p_max_verts_per_poly, p_min_normal_len_sq, p_max_y_deviation,
			p_min_sin_sq_q30, p_min_edge_len, p_min_altitude, p_fallback_y_dev, p_min_collapse_len);
	if (p_max_verts_per_poly >= 3) {
		cap_poly_vertices(r_mesh, p_max_verts_per_poly, p_min_sin_sq_q30, p_min_edge_len, p_min_altitude);
	}
}

void PostProcess::clean_small_polys(Baker::NavMeshData &r_mesh, u32 p_max_verts_per_poly,
		const Math::U128 &p_min_normal_len_sq, i32 p_max_y_deviation, u32 p_min_sin_sq_q30,
		i32 p_min_edge_len, i32 p_min_altitude, i32 p_fallback_y_dev, i32 p_min_collapse_len) const {
	if (r_mesh.polys.is_empty() || r_mesh.vertices.is_empty()) {
		return;
	}

	const u64 min_edge_sq = static_cast<u64>(MAX(1, p_min_edge_len)) * static_cast<u64>(MAX(1, p_min_edge_len));
	const u64 min_alt_sq = static_cast<u64>(MAX(1, p_min_altitude)) * static_cast<u64>(MAX(1, p_min_altitude));

	auto needs_cleanup = [&](const Vector<Baker::NavPolyVert> &poly) -> bool {
		PolyGeom::MetricsXZ m;
		_calc_poly_metrics_xz(poly, r_mesh.vertices, m);
		return !PolyGeom::check_metrics_quality(m, true, min_edge_sq, min_alt_sq, false, p_min_sin_sq_q30, p_min_normal_len_sq);
	};

	Vector<Vector<Baker::NavPolyVert>> polys;
	_unpack_polys(r_mesh, polys);

	const i32 pass1_y = MAX(1, p_max_y_deviation);
	const i32 pass2_y = MAX(pass1_y * 2, p_fallback_y_dev);
	const i32 pass_y_devs[2] = { pass1_y, pass2_y };
	const u32 num_passes = (pass2_y > pass1_y) ? 2 : 1;

	const u64 max_collapse_len = static_cast<u64>(MAX(MAX(1, p_min_edge_len) * 5, MAX(1, p_min_collapse_len)));
	const u64 max_collapse_len_sq = max_collapse_len * max_collapse_len;

	Vector<Vector<u32>> vert_polys;
	vert_polys.resize(r_mesh.vertices.size());

	auto add_vert_poly = [&](u32 p_vert, u32 p_poly) {
		Vector<u32> &vp = vert_polys[p_vert];
		for (u32 k = 0; k < vp.size(); ++k) {
			if (vp[k] == p_poly) {
				return;
			}
		}
		vp.push_back(p_poly);
	};

	for (u32 pass = 0; pass < num_passes; ++pass) {
		const u64 curr_y_dev = static_cast<u64>(pass_y_devs[pass]);
		bool changed = true;

		while (changed) {
			changed = false;

			for (u32 v = 0; v < vert_polys.size(); ++v) {
				vert_polys[v].clear();
			}
			for (u32 p = 0; p < polys.size(); ++p) {
				for (u32 k = 0; k < polys[p].size(); ++k) {
					add_vert_poly(polys[p][k].vert, p);
				}
			}

			for (u32 i = 0; i < polys.size(); ++i) {
				if (polys[i].size() < 3 || !needs_cleanup(polys[i])) {
					continue;
				}
				const Vector<Baker::NavPolyVert> &pa = polys[i];

				// 1. Direct convex merge into an adjacent neighbor (0 gaps).
				bool found_merge = false;
				u64 best_len_sq = 0;
				u32 best_j = UINT32_MAX;
				u32 best_ea = 0, best_eb = 0;

				for (u32 ea = 0; ea < pa.size(); ++ea) {
					const u32 u = pa[ea].vert;
					const u32 v = pa[(ea + 1) % pa.size()].vert;
					const Vector<u32> &cands = vert_polys[u];

					for (u32 ci = 0; ci < cands.size(); ++ci) {
						const u32 j = cands[ci];
						if (j == i || polys[j].size() < 3) {
							continue;
						}
						const Vector<Baker::NavPolyVert> &pb = polys[j];
						if (pa.size() + pb.size() - 2 > p_max_verts_per_poly) {
							continue;
						}

						for (u32 eb = 0; eb < pb.size(); ++eb) {
							if (pb[eb].vert == v && pb[(eb + 1) % pb.size()].vert == u) {
								const u64 len_sq = IPoint3::dist_sq_xz(r_mesh.vertices[u], r_mesh.vertices[v]);
								if (!found_merge || len_sq > best_len_sq) {
									Vector<Baker::NavPolyVert> merged;
									for (u32 k = 1; k < pa.size(); ++k) {
										merged.push_back(pa[(ea + k) % pa.size()]);
									}
									for (u32 k = 1; k < pb.size(); ++k) {
										merged.push_back(pb[(eb + k) % pb.size()]);
									}
									if (_is_poly_valid_strict(merged, r_mesh.vertices, curr_y_dev,
												min_edge_sq, min_alt_sq, p_min_sin_sq_q30)) {
										found_merge = true;
										best_len_sq = len_sq;
										best_j = j;
										best_ea = ea;
										best_eb = eb;
									}
								}
							}
						}
					}
				}

				if (found_merge && best_j != UINT32_MAX) {
					const Vector<Baker::NavPolyVert> &pb = polys[best_j];
					Vector<Baker::NavPolyVert> merged;
					for (u32 k = 1; k < pa.size(); ++k) {
						merged.push_back(pa[(best_ea + k) % pa.size()]);
					}
					for (u32 k = 1; k < pb.size(); ++k) {
						merged.push_back(pb[(best_eb + k) % pb.size()]);
					}
					polys[i] = merged;
					polys[best_j].clear();
					for (u32 k = 0; k < merged.size(); ++k) {
						add_vert_poly(merged[k].vert, i);
					}
					changed = true;
					continue;
				}

				// 2. 2-to-2 Edge Flip with an adjacent triangle (0 gaps; fixes obtuse slivers).
				if (pa.size() == 3) {
					bool flipped = false;
					const u32 pa_bad = needs_cleanup(pa) ? 1u : 0u;

					for (u32 ea = 0; ea < 3 && !flipped; ++ea) {
						const u32 u = pa[ea].vert;
						const u32 v = pa[(ea + 1) % 3].vert;
						const u32 a = pa[(ea + 2) % 3].vert;
						const u8 flag_au = pa[(ea + 2) % 3].edge_flags;
						const u8 flag_va = pa[(ea + 1) % 3].edge_flags;
						const Vector<u32> &cands = vert_polys[u];

						for (u32 ci = 0; ci < cands.size(); ++ci) {
							const u32 j = cands[ci];
							if (j == i || polys[j].size() != 3) {
								continue;
							}
							const Vector<Baker::NavPolyVert> &pb = polys[j];
							for (u32 eb = 0; eb < 3; ++eb) {
								if (pb[eb].vert != v || pb[(eb + 1) % 3].vert != u) {
									continue;
								}
								const u32 d = pb[(eb + 2) % 3].vert;
								if (d == a) {
									continue;
								}
								const u8 flag_dv = pb[(eb + 2) % 3].edge_flags;
								const u8 flag_ud = pb[(eb + 1) % 3].edge_flags;

								Vector<Baker::NavPolyVert> new_a, new_b;
								new_a.push_back({ a, flag_au });
								new_a.push_back({ u, flag_ud });
								new_a.push_back({ d, Baker::EDGE_NONE });

								new_b.push_back({ d, flag_dv });
								new_b.push_back({ v, flag_va });
								new_b.push_back({ a, Baker::EDGE_NONE });

								const u32 quad_idx[4] = { a, u, d, v };
								if (!PolyGeom::is_poly_coplanar_y(r_mesh.vertices.ptr(), quad_idx, 4, curr_y_dev) ||
										!_is_poly_valid_strict(new_a, r_mesh.vertices, curr_y_dev, min_edge_sq, min_alt_sq, p_min_sin_sq_q30) ||
										!_is_poly_valid_strict(new_b, r_mesh.vertices, curr_y_dev, min_edge_sq, min_alt_sq, p_min_sin_sq_q30)) {
									continue;
								}

								// Prevent ping-ponging: require strictly fewer bad polys, or strict quality improvement.
								const u32 old_bad = pa_bad + (needs_cleanup(pb) ? 1u : 0u);
								const u32 new_bad = (needs_cleanup(new_a) ? 1u : 0u) + (needs_cleanup(new_b) ? 1u : 0u);
								if (new_bad > old_bad) {
									continue;
								}
								if (new_bad == old_bad) {
									PolyGeom::MetricsXZ ma_old, mb_old, ma_new, mb_new;
									_calc_poly_metrics_xz(pa, r_mesh.vertices, ma_old);
									_calc_poly_metrics_xz(pb, r_mesh.vertices, mb_old);
									_calc_poly_metrics_xz(new_a, r_mesh.vertices, ma_new);
									_calc_poly_metrics_xz(new_b, r_mesh.vertices, mb_new);

									const PolyGeom::MetricsXZ &w_old = (Math::compare_sin_turn(
																				ma_old.min_sin_cross, ma_old.min_sin_len1_sq, ma_old.min_sin_len2_sq,
																				mb_old.min_sin_cross, mb_old.min_sin_len1_sq, mb_old.min_sin_len2_sq) <= 0)
											? ma_old
											: mb_old;
									const PolyGeom::MetricsXZ &w_new = (Math::compare_sin_turn(
																				ma_new.min_sin_cross, ma_new.min_sin_len1_sq, ma_new.min_sin_len2_sq,
																				mb_new.min_sin_cross, mb_new.min_sin_len1_sq, mb_new.min_sin_len2_sq) <= 0)
											? ma_new
											: mb_new;

									const int sin_cmp = Math::compare_sin_turn(
											w_new.min_sin_cross, w_new.min_sin_len1_sq, w_new.min_sin_len2_sq,
											w_old.min_sin_cross, w_old.min_sin_len1_sq, w_old.min_sin_len2_sq);
									if (sin_cmp < 0) {
										continue;
									}
									if (sin_cmp == 0) {
										const Math::U128 old_min_n = (ma_old.newell_len_sq <= mb_old.newell_len_sq) ? ma_old.newell_len_sq : mb_old.newell_len_sq;
										const Math::U128 new_min_n = (ma_new.newell_len_sq <= mb_new.newell_len_sq) ? ma_new.newell_len_sq : mb_new.newell_len_sq;
										if (new_min_n <= old_min_n) {
											continue;
										}
									}
								}

								polys[i] = new_a;
								polys[j] = new_b;
								add_vert_poly(d, i);
								add_vert_poly(a, j);
								flipped = true;
								changed = true;
								break;
							}
							if (flipped) {
								break;
							}
						}
					}
					if (flipped) {
						continue;
					}
				}

				// 3. Constrained Short-Edge Collapse (0 gaps; fixes T-junction / split slivers).
				bool collapsed = false;
				for (u32 ea = 0; ea < pa.size() && !collapsed; ++ea) {
					const u32 u = pa[ea].vert;
					const u32 v = pa[(ea + 1) % pa.size()].vert;
					const IPoint3 &pu = r_mesh.vertices[u];
					const IPoint3 &pv = r_mesh.vertices[v];
					if (IPoint3::dist_sq_xz(pu, pv) > max_collapse_len_sq) {
						continue;
					}
					if (Math::uabs64(static_cast<i64>(pv.y) - pu.y) > curr_y_dev) {
						continue;
					}

					const u32 dirs[2][2] = { { v, u }, { u, v } };
					for (u32 dir = 0; dir < 2 && !collapsed; ++dir) {
						const u32 v_drop = dirs[dir][0];
						const u32 v_keep = dirs[dir][1];

						bool ok = true;
						Vector<u32> affected_indices;
						Vector<Vector<Baker::NavPolyVert>> affected_sims;
						const Vector<u32> &drop_cands = vert_polys[v_drop];

						for (u32 ci = 0; ci < drop_cands.size(); ++ci) {
							const u32 p_idx = drop_cands[ci];
							if (polys[p_idx].size() < 3) {
								continue;
							}
							const Vector<Baker::NavPolyVert> &orig = polys[p_idx];
							bool has_drop = false;
							for (u32 k = 0; k < orig.size(); ++k) {
								if (orig[k].vert == v_drop) {
									has_drop = true;
									break;
								}
							}
							if (!has_drop) {
								continue;
							}

							Vector<Baker::NavPolyVert> sim;
							for (u32 k = 0; k < orig.size(); ++k) {
								Baker::NavPolyVert pvert = orig[k];
								if (pvert.vert == v_drop) {
									pvert.vert = v_keep;
								}
								if (!sim.is_empty() && sim[sim.size() - 1].vert == pvert.vert) {
									sim[sim.size() - 1].edge_flags = pvert.edge_flags;
								} else {
									sim.push_back(pvert);
								}
							}
							if (sim.size() > 1 && sim[sim.size() - 1].vert == sim[0].vert) {
								sim.remove(sim.size() - 1);
							}

							if (sim.size() >= 3) {
								const bool orig_valid = _is_poly_valid_strict(orig, r_mesh.vertices, curr_y_dev,
										min_edge_sq, min_alt_sq, p_min_sin_sq_q30);
								const bool sim_valid = _is_poly_valid_strict(sim, r_mesh.vertices, curr_y_dev,
										min_edge_sq, min_alt_sq, p_min_sin_sq_q30);
								if (orig_valid && !sim_valid) {
									ok = false;
									break;
								}
								if (!sim_valid) {
									PolyGeom::MetricsXZ m1, m2;
									_calc_poly_metrics_xz(orig, r_mesh.vertices, m1);
									_calc_poly_metrics_xz(sim, r_mesh.vertices, m2);
									if (m2.dup_vert || m2.has_degenerate_edge || m2.area2 <= 0 ||
											!_is_poly_coplanar_y(sim, r_mesh.vertices, curr_y_dev) ||
											Math::compare_sin_turn(m2.min_sin_cross, m2.min_sin_len1_sq, m2.min_sin_len2_sq,
													m1.min_sin_cross, m1.min_sin_len1_sq, m1.min_sin_len2_sq) <= 0) {
										ok = false;
										break;
									}
								}
							}

							affected_indices.push_back(p_idx);
							affected_sims.push_back(sim);
						}

						if (ok && !affected_indices.is_empty()) {
							for (u32 ai = 0; ai < affected_indices.size(); ++ai) {
								const u32 p_idx = affected_indices[ai];
								if (affected_sims[ai].size() < 3) {
									polys[p_idx].clear();
								} else {
									polys[p_idx] = affected_sims[ai];
									add_vert_poly(v_keep, p_idx);
								}
							}
							collapsed = true;
							changed = true;
						}
					}
				}
			}

			if (changed) {
				u32 write_p = 0;
				for (u32 p = 0; p < polys.size(); ++p) {
					if (polys[p].size() >= 3) {
						if (write_p != p) {
							polys[write_p] = polys[p];
						}
						write_p++;
					}
				}
				polys.resize(write_p);
			}
		}
	}

	_pack_polys(polys, r_mesh);
}

void PostProcess::enforce_strict_convexity(Baker::NavMeshData &r_mesh, u32 p_min_sin_sq_q30,
		i32 p_min_edge_len, i32 p_min_altitude) const {
	if (r_mesh.polys.is_empty() || r_mesh.vertices.is_empty()) {
		return;
	}

	const u64 min_edge_sq = static_cast<u64>(MAX(1, p_min_edge_len)) * static_cast<u64>(MAX(1, p_min_edge_len));
	const u64 min_alt_sq = static_cast<u64>(MAX(1, p_min_altitude)) * static_cast<u64>(MAX(1, p_min_altitude));

	Vector<Baker::NavPolyVert> new_poly_verts;
	Vector<Baker::NavPoly> new_polys;
	Vector<Vector<Baker::NavPolyVert>> pending;
	Vector<bool> is_bad;
	u32 stack_idx[64];
	Vector<u32> heap_idx;

	for (u32 p = 0; p < r_mesh.polys.size(); ++p) {
		const Baker::NavPoly &poly = r_mesh.polys[p];
		if (poly.num_indices < 3) {
			continue;
		}

		pending.clear();
		Vector<Baker::NavPolyVert> root;
		root.resize(poly.num_indices);
		for (u32 k = 0; k < poly.num_indices; ++k) {
			root[k] = r_mesh.poly_verts[poly.first_index + k];
		}
		pending.push_back(root);

		while (!pending.is_empty()) {
			const u32 last_idx = pending.size() - 1;
			Vector<Baker::NavPolyVert> curr = pending[last_idx];
			pending.remove(last_idx);

			const u32 m = curr.size();
			if (m < 3) {
				continue;
			}

			i64 area2 = 0;
			for (u32 k = 0; k < m; ++k) {
				const IPoint3 &a = r_mesh.vertices[curr[k].vert];
				const IPoint3 &b = r_mesh.vertices[curr[(k + 1) % m].vert];
				area2 += static_cast<i64>(a.x) * b.z - static_cast<i64>(b.x) * a.z;
			}
			if (area2 == 0) {
				continue;
			}

			if (m == 3) {
				_emit_poly(curr, new_poly_verts, new_polys);
				continue;
			}

			const i64 sign = (area2 > 0) ? 1 : -1;

			is_bad.resize(m);
			bool any_bad = false;
			for (u32 i = 0; i < m; ++i) {
				const IPoint3 &a = r_mesh.vertices[curr[(i + m - 1) % m].vert];
				const IPoint3 &b = r_mesh.vertices[curr[i].vert];
				const IPoint3 &c = r_mesh.vertices[curr[(i + 1) % m].vert];

				const u64 lab_sq = IPoint3::dist_sq_xz(a, b);
				const u64 lbc_sq = IPoint3::dist_sq_xz(b, c);
				const i64 cross = IPoint3::cross_xz(a, b, c) * sign;
				const bool bad = !Math::sin_turn_greater_than(cross, lab_sq, lbc_sq, false, p_min_sin_sq_q30);
				is_bad[i] = bad;
				if (bad) {
					any_bad = true;
				}
			}

			if (!any_bad) {
				_emit_poly(curr, new_poly_verts, new_polys);
				continue;
			}

			const u32 *idx_ptr = _poly_vert_indices(curr, stack_idx, heap_idx);
			u32 best_i = UINT32_MAX;
			u32 best_j = UINT32_MAX;
			bool best_tier1 = false;
			bool best_both_bad = false;
			u64 best_len_sq = UINT64_MAX;

			for (u32 i = 0; i < m; ++i) {
				if (!is_bad[i]) {
					continue;
				}
				const u32 prev_i = (i + m - 1) % m;
				const u32 next_i = (i + 1) % m;

				for (u32 j = 0; j < m; ++j) {
					if (j == i || j == prev_i || j == next_i) {
						continue;
					}

					const bool tier1 = _diagonal_preserves_quality_xz(curr, r_mesh.vertices, i, j,
							min_edge_sq, min_alt_sq, p_min_sin_sq_q30);
					if (best_tier1 && !tier1) {
						continue;
					}

					const bool both_bad = is_bad[j];
					if (tier1 == best_tier1 && best_both_bad && !both_bad) {
						continue;
					}

					const u64 len_sq = IPoint3::dist_sq_xz(r_mesh.vertices[curr[i].vert], r_mesh.vertices[curr[j].vert]);
					if (tier1 == best_tier1 && both_bad == best_both_bad && len_sq >= best_len_sq) {
						continue;
					}

					if (PolyGeom::is_diagonal_valid_xz(r_mesh.vertices.ptr(), idx_ptr, m, sign, i, j)) {
						best_i = i;
						best_j = j;
						best_tier1 = tier1;
						best_both_bad = both_bad;
						best_len_sq = len_sq;
					}
				}
			}

			if (best_i == UINT32_MAX) {
				_emit_poly(curr, new_poly_verts, new_polys);
				continue;
			}

			u32 lo = best_i;
			u32 hi = best_j;
			if (lo > hi) {
				const u32 tmp = lo;
				lo = hi;
				hi = tmp;
			}

			Vector<Baker::NavPolyVert> sub1;
			Vector<Baker::NavPolyVert> sub2;
			_split_poly_diagonal(curr, lo, hi, sub1, sub2);

			pending.push_back(sub2);
			pending.push_back(sub1);
		}
	}

	r_mesh.poly_verts = new_poly_verts;
	r_mesh.polys = new_polys;
}

void PostProcess::remove_t_junctions(Baker::NavMeshData &r_mesh, i32 p_xz_eps, i32 p_y_eps,
		i32 p_tile_origin_x, i32 p_tile_origin_z, i32 p_tile_width, i32 p_offseam_y_eps) const {
	if (r_mesh.polys.is_empty() || r_mesh.vertices.is_empty()) {
		return;
	}

	// 1. Collect all directed edges across the entire mesh.
	std::unordered_map<u64, u8> directed_edges;
	directed_edges.reserve(r_mesh.poly_verts.size());

	for (u32 p = 0; p < r_mesh.polys.size(); ++p) {
		const Baker::NavPoly &poly = r_mesh.polys[p];
		for (u32 k = 0; k < poly.num_indices; ++k) {
			const u32 u = r_mesh.poly_verts[poly.first_index + k].vert;
			const u32 v = r_mesh.poly_verts[poly.first_index + ((k + 1) % poly.num_indices)].vert;
			directed_edges[_make_edge_key(u, v)] = 1;
		}
	}

	// 2. Collect unique vertices belonging to unmatched edges (outer borders & T-junction seams).
	Vector<bool> is_open_vert;
	is_open_vert.resize(r_mesh.vertices.size());
	for (u32 i = 0; i < is_open_vert.size(); ++i) {
		is_open_vert[i] = false;
	}

	Vector<OpenVert> open_verts;
	for (u32 p = 0; p < r_mesh.polys.size(); ++p) {
		const Baker::NavPoly &poly = r_mesh.polys[p];
		for (u32 k = 0; k < poly.num_indices; ++k) {
			const u32 u = r_mesh.poly_verts[poly.first_index + k].vert;
			const u32 v = r_mesh.poly_verts[poly.first_index + ((k + 1) % poly.num_indices)].vert;
			if (directed_edges.count(_make_edge_key(v, u)) == 0) {
				if (!is_open_vert[u]) {
					is_open_vert[u] = true;
					open_verts.push_back({ u, r_mesh.vertices[u].x });
				}
				if (!is_open_vert[v]) {
					is_open_vert[v] = true;
					open_verts.push_back({ v, r_mesh.vertices[v].x });
				}
			}
		}
	}

	if (open_verts.is_empty()) {
		return;
	}

	open_verts.sort();

	Vector<SplitVert> splits;
	Vector<Baker::NavPolyVert> new_poly_verts;

	const u64 xz_eps = static_cast<u64>(MAX(0, p_xz_eps));
	const u64 xz_eps_sq = xz_eps * xz_eps;
	const u64 seam_y_eps = static_cast<u64>(MAX(0, p_y_eps));
	const u64 offseam_y_eps = (p_tile_width > 0 && p_offseam_y_eps >= 0)
			? static_cast<u64>(p_offseam_y_eps)
			: seam_y_eps;

	auto is_on_seam = [&](i32 p_coord, i32 p_origin) -> bool {
		if (p_tile_width <= 0) {
			return false;
		}
		const i64 rel = static_cast<i64>(p_coord) - static_cast<i64>(p_origin);
		i64 rem = rel % static_cast<i64>(p_tile_width);
		if (rem < 0) {
			rem += static_cast<i64>(p_tile_width);
		}
		return rem <= static_cast<i64>(xz_eps) || rem >= static_cast<i64>(p_tile_width) - static_cast<i64>(xz_eps);
	};

	// 3. Rebuild flat poly_verts buffer while inserting collinear T-junction vertices.
	for (u32 p = 0; p < r_mesh.polys.size(); ++p) {
		Baker::NavPoly &poly = r_mesh.polys[p];
		const u32 old_first = poly.first_index;
		const u32 old_count = poly.num_indices;
		const u32 new_first = new_poly_verts.size();

		for (u32 k = 0; k < old_count; ++k) {
			const u32 idx_pos = old_first + k;
			const u32 u = r_mesh.poly_verts[idx_pos].vert;
			const u32 v = r_mesh.poly_verts[old_first + ((k + 1) % old_count)].vert;
			const bool has_twin = (directed_edges.count(_make_edge_key(v, u)) != 0);
			const u8 eflag = has_twin ? Baker::EDGE_NONE : r_mesh.poly_verts[idx_pos].edge_flags;

			new_poly_verts.push_back({ u, eflag });

			if (has_twin) {
				continue;
			}

			const IPoint3 &A = r_mesh.vertices[u];
			const IPoint3 &B = r_mesh.vertices[v];

			///
			const bool edge_on_seam = (p_tile_width > 0) &&
					((Math::uabs64(static_cast<i64>(B.x) - A.x) <= xz_eps && is_on_seam(A.x, p_tile_origin_x) && is_on_seam(B.x, p_tile_origin_x)) ||
							(Math::uabs64(static_cast<i64>(B.z) - A.z) <= xz_eps && is_on_seam(A.z, p_tile_origin_z) && is_on_seam(B.z, p_tile_origin_z)));
			const u64 y_eps = edge_on_seam ? seam_y_eps : offseam_y_eps;
			///

			const i64 dx = static_cast<i64>(B.x) - A.x;
			const i64 dy = static_cast<i64>(B.y) - A.y;
			const i64 dz = static_cast<i64>(B.z) - A.z;
			const u64 len_sq = static_cast<u64>(dx * dx) + static_cast<u64>(dz * dz);
			if (len_sq == 0) {
				continue;
			}

			const i64 min_x = MIN(static_cast<i64>(A.x), static_cast<i64>(B.x)) - static_cast<i64>(xz_eps);
			const i64 max_x = MAX(static_cast<i64>(A.x), static_cast<i64>(B.x)) + static_cast<i64>(xz_eps);
			const i64 min_z = MIN(static_cast<i64>(A.z), static_cast<i64>(B.z)) - static_cast<i64>(xz_eps);
			const i64 max_z = MAX(static_cast<i64>(A.z), static_cast<i64>(B.z)) + static_cast<i64>(xz_eps);

			u32 lo = 0;
			u32 hi = open_verts.size();
			while (lo < hi) {
				const u32 mid = lo + (hi - lo) / 2;
				if (static_cast<i64>(open_verts[mid].x) < min_x) {
					lo = mid + 1;
				} else {
					hi = mid;
				}
			}

			splits.clear();
			for (u32 ov_i = lo; ov_i < open_verts.size(); ++ov_i) {
				const OpenVert &ov = open_verts[ov_i];
				if (static_cast<i64>(ov.x) > max_x) {
					break;
				}
				const u32 c_idx = ov.v_idx;
				if (c_idx == u || c_idx == v) {
					continue;
				}

				const IPoint3 &P = r_mesh.vertices[c_idx];
				if (static_cast<i64>(P.z) < min_z || static_cast<i64>(P.z) > max_z) {
					continue;
				}

				if (IPoint3::dist_sq_xz(P, A) <= xz_eps_sq || IPoint3::dist_sq_xz(P, B) <= xz_eps_sq) {
					continue;
				}

				const i64 apx = static_cast<i64>(P.x) - A.x;
				const i64 apz = static_cast<i64>(P.z) - A.z;
				const i64 dot = apx * dx + apz * dz;
				if (dot <= 0 || static_cast<u64>(dot) >= len_sq) {
					continue;
				}

				const i64 cross = apx * dz - apz * dx;
				const u64 abs_c = Math::uabs64(cross);
				if (Math::U128::mul_u64(abs_c, abs_c) > Math::U128::mul_u64(xz_eps_sq, len_sq)) {
					continue;
				}

				const i64 apy = static_cast<i64>(P.y) - A.y;
				const Math::U128 t1 = Math::U128::mul_u64(Math::uabs64(apy), len_sq);
				const Math::U128 t2 = Math::U128::mul_u64(static_cast<u64>(dot), Math::uabs64(dy));
				const bool neg1 = (apy < 0);
				const bool neg2 = (dy >= 0);
				const Math::U128 abs_y_num = (neg1 == neg2)
						? (t1 + t2)
						: ((t1 >= t2) ? (t1 - t2) : (t2 - t1));
				if (abs_y_num > Math::U128::mul_u64(y_eps, len_sq)) {
					continue;
				}

				splits.push_back({ c_idx, static_cast<u64>(dot) });
			}

			if (!splits.is_empty()) {
				splits.sort();
				u32 last_split_v = u;
				for (u32 s = 0; s < splits.size(); ++s) {
					const u32 sv = splits[s].v_idx;
					if (IPoint3::dist_sq_xz(r_mesh.vertices[sv], r_mesh.vertices[last_split_v]) <= xz_eps_sq ||
							IPoint3::dist_sq_xz(r_mesh.vertices[sv], B) <= xz_eps_sq) {
						continue;
					}
					new_poly_verts.push_back({ sv, eflag });
					last_split_v = sv;
				}
			}
		}

		poly.first_index = new_first;
		poly.num_indices = new_poly_verts.size() - new_first;
	}

	r_mesh.poly_verts = new_poly_verts;
}

void PostProcess::cap_poly_vertices(Baker::NavMeshData &r_mesh, u32 p_max_verts_per_poly,
		u32 p_min_sin_sq_q30, i32 p_min_edge_len, i32 p_min_altitude) const {
	if (r_mesh.polys.is_empty() || r_mesh.vertices.is_empty()) {
		return;
	}

	const u32 max_verts = MAX(static_cast<u32>(3), p_max_verts_per_poly);
	const u64 min_edge_sq = static_cast<u64>(MAX(1, p_min_edge_len)) * static_cast<u64>(MAX(1, p_min_edge_len));
	const u64 min_alt_sq = static_cast<u64>(MAX(1, p_min_altitude)) * static_cast<u64>(MAX(1, p_min_altitude));

	bool any_oversized = false;
	for (u32 p = 0; p < r_mesh.polys.size(); ++p) {
		if (r_mesh.polys[p].num_indices > max_verts) {
			any_oversized = true;
			break;
		}
	}
	if (!any_oversized) {
		return;
	}

	Vector<Baker::NavPolyVert> new_poly_verts;
	Vector<Baker::NavPoly> new_polys;
	Vector<Vector<Baker::NavPolyVert>> pending;
	u32 stack_idx[64];
	Vector<u32> heap_idx;

	for (u32 p = 0; p < r_mesh.polys.size(); ++p) {
		const Baker::NavPoly &poly = r_mesh.polys[p];

		if (poly.num_indices <= max_verts) {
			Baker::NavPoly out_poly;
			out_poly.first_index = new_poly_verts.size();
			out_poly.num_indices = poly.num_indices;
			for (u32 k = 0; k < poly.num_indices; ++k) {
				new_poly_verts.push_back(r_mesh.poly_verts[poly.first_index + k]);
			}
			new_polys.push_back(out_poly);
			continue;
		}

		pending.clear();
		Vector<Baker::NavPolyVert> root;
		root.resize(poly.num_indices);
		for (u32 k = 0; k < poly.num_indices; ++k) {
			root[k] = r_mesh.poly_verts[poly.first_index + k];
		}
		pending.push_back(root);

		while (!pending.is_empty()) {
			const u32 last_idx = pending.size() - 1;
			Vector<Baker::NavPolyVert> curr = pending[last_idx];
			pending.remove(last_idx);

			const u32 m = curr.size();
			if (m < 3) {
				continue;
			}
			if (m <= max_verts) {
				_emit_poly(curr, new_poly_verts, new_polys);
				continue;
			}

			i64 area2 = 0;
			for (u32 k = 0; k < m; ++k) {
				const IPoint3 &a = r_mesh.vertices[curr[k].vert];
				const IPoint3 &b = r_mesh.vertices[curr[(k + 1) % m].vert];
				area2 += static_cast<i64>(a.x) * b.z - static_cast<i64>(b.x) * a.z;
			}
			if (area2 == 0) {
				continue;
			}
			const i64 sign = (area2 > 0) ? 1 : -1;
			const u32 *idx_ptr = _poly_vert_indices(curr, stack_idx, heap_idx);

			u32 best_i = UINT32_MAX;
			u32 best_j = UINT32_MAX;
			bool best_tier1 = false;
			u32 best_imbalance = UINT32_MAX;
			u64 best_len_sq = UINT64_MAX;

			for (u32 i = 0; i < m; ++i) {
				for (u32 j = i + 2; j < m; ++j) {
					if (i == 0 && j == m - 1) {
						continue;
					}

					const bool tier1 = _diagonal_preserves_quality_xz(curr, r_mesh.vertices, i, j,
							min_edge_sq, min_alt_sq, p_min_sin_sq_q30);
					if (best_tier1 && !tier1) {
						continue;
					}

					const u32 sub1_count = (j - i) + 1;
					const u32 sub2_count = (m - (j - i)) + 1;
					const u32 imbalance = (sub1_count > sub2_count) ? (sub1_count - sub2_count) : (sub2_count - sub1_count);

					if (tier1 == best_tier1 && imbalance > best_imbalance) {
						continue;
					}

					const u64 len_sq = IPoint3::dist_sq_xz(r_mesh.vertices[curr[i].vert], r_mesh.vertices[curr[j].vert]);
					if (tier1 == best_tier1 && imbalance == best_imbalance && len_sq >= best_len_sq) {
						continue;
					}

					if (PolyGeom::is_diagonal_valid_xz(r_mesh.vertices.ptr(), idx_ptr, m, sign, i, j)) {
						best_i = i;
						best_j = j;
						best_tier1 = tier1;
						best_imbalance = imbalance;
						best_len_sq = len_sq;
					}
				}
			}

			if (best_i == UINT32_MAX) {
				_emit_poly(curr, new_poly_verts, new_polys);
				continue;
			}

			Vector<Baker::NavPolyVert> sub1;
			Vector<Baker::NavPolyVert> sub2;
			_split_poly_diagonal(curr, best_i, best_j, sub1, sub2);

			pending.push_back(sub2);
			pending.push_back(sub1);
		}
	}

	r_mesh.poly_verts = new_poly_verts;
	r_mesh.polys = new_polys;
}

} // namespace NavPhysics
