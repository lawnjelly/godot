// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#include "navphysics_baker.h"
#include "navphysics_post_process.h"
#include <cmath>

namespace NavPhysics {

static inline i64 _floor_div(i64 p_a, i64 p_b) {
	return (p_a >= 0) ? (p_a / p_b) : ((p_a - p_b + 1) / p_b);
}

static inline i64 _round_div_bary_s128(i64 p_w1, i64 p_dy1, i64 p_w2, i64 p_dy2, u64 p_abs_area2) {
	const Math::U128 t1 = Math::U128::mul_u64(Math::uabs64(p_w1), Math::uabs64(p_dy1));
	const Math::U128 t2 = Math::U128::mul_u64(Math::uabs64(p_w2), Math::uabs64(p_dy2));
	const bool neg1 = (p_w1 != 0 && p_dy1 != 0) && ((p_w1 < 0) != (p_dy1 < 0));
	const bool neg2 = (p_w2 != 0 && p_dy2 != 0) && ((p_w2 < 0) != (p_dy2 < 0));

	Math::U128 pos(0, 0);
	Math::U128 neg(0, 0);
	if (neg1) {
		neg = neg + t1;
	} else {
		pos = pos + t1;
	}
	if (neg2) {
		neg = neg + t2;
	} else {
		pos = pos + t2;
	}

	const bool out_neg = (neg > pos);
	const Math::U128 mag = out_neg ? (neg - pos) : (pos - neg);
	const Math::U128 rounded = mag + Math::U128::from_u64(p_abs_area2 >> 1);
	const u64 q = Math::_div_u128_u64(rounded, p_abs_area2);
	return out_neg ? -static_cast<i64>(q) : static_cast<i64>(q);
}

void Baker::_merge_small_regions(u32 min_region_area) {
	if (min_region_area <= 1 || open_spans.is_empty()) {
		return;
	}

	const u32 grid_dim = 192;
	constexpr u32 CORE_MIN = 32;
	constexpr u32 CORE_MAX = 160;

	bool merged_any = true;
	while (merged_any) {
		merged_any = false;

		u16 max_reg = 0;
		for (u32 z = CORE_MIN; z < CORE_MAX; ++z) {
			for (u32 x = CORE_MIN; x < CORE_MAX; ++x) {
				const OpenCell &cell = open_cells[z * grid_dim + x];
				for (u32 i = 0; i < cell.count; ++i) {
					const u16 r = open_spans[cell.index + i].region_id;
					if (r > max_reg) {
						max_reg = r;
					}
				}
			}
		}
		if (max_reg == 0) {
			return;
		}

		Vector<u32> reg_area;
		reg_area.resize(max_reg + 1);
		for (u32 i = 0; i < reg_area.size(); ++i) {
			reg_area[i] = 0;
		}
		for (u32 z = CORE_MIN; z < CORE_MAX; ++z) {
			for (u32 x = CORE_MIN; x < CORE_MAX; ++x) {
				const OpenCell &cell = open_cells[z * grid_dim + x];
				for (u32 i = 0; i < cell.count; ++i) {
					const u16 r = open_spans[cell.index + i].region_id;
					if (r != 0) {
						reg_area[r]++;
					}
				}
			}
		}

		_trace_region_contours(contours, false);

		Vector<u16> remap;
		remap.resize(max_reg + 1);
		for (u32 i = 0; i <= max_reg; ++i) {
			remap[i] = static_cast<u16>(i);
		}

		for (u32 c = 0; c < contours.size(); ++c) {
			const RegionContour &rc = contours[c];
			const u16 r = rc.region_id;
			if (r == 0 || reg_area[r] >= min_region_area || rc.verts.size() < 3) {
				continue;
			}

			// Find neighbor regions that touch 'r' along exactly 1 contiguous boundary arc
			// (guarantees merging won't create holes around pillars/obstacles).
			struct NeighborInfo {
				u16 reg;
				u32 edges;
				u32 arcs;
			};
			Vector<NeighborInfo> neighbors;
			const u32 vn = rc.verts.size();

			for (u32 k = 0; k < vn; ++k) {
				const u16 nreg = rc.verts[k].neighbor_reg;
				const u16 prev_nreg = rc.verts[(k + vn - 1) % vn].neighbor_reg;
				if (nreg == 0) {
					continue;
				}
				u32 idx = UINT32_MAX;
				for (u32 ni = 0; ni < neighbors.size(); ++ni) {
					if (neighbors[ni].reg == nreg) {
						idx = ni;
						break;
					}
				}
				if (idx == UINT32_MAX) {
					idx = neighbors.size();
					neighbors.push_back({ nreg, 0, 0 });
				}
				neighbors[idx].edges++;
				if (prev_nreg != nreg) {
					neighbors[idx].arcs++;
				}
			}

			u16 best_target = 0;
			u32 best_edges = 0;
			for (u32 ni = 0; ni < neighbors.size(); ++ni) {
				const u16 cand = neighbors[ni].reg;
				if (neighbors[ni].arcs == 1 && remap[cand] == cand &&
						(reg_area[cand] > reg_area[r] || (reg_area[cand] == reg_area[r] && cand > r))) {
					if (neighbors[ni].edges > best_edges) {
						best_edges = neighbors[ni].edges;
						best_target = cand;
					}
				}
			}

			if (best_target != 0) {
				remap[r] = best_target;
				reg_area[best_target] += reg_area[r];
				merged_any = true;
				break;
			}
		}

		if (merged_any) {
			for (u32 z = CORE_MIN; z < CORE_MAX; ++z) {
				for (u32 x = CORE_MIN; x < CORE_MAX; ++x) {
					const OpenCell &cell = open_cells[z * grid_dim + x];
					for (u32 i = 0; i < cell.count; ++i) {
						OpenSpan &s = open_spans[cell.index + i];
						if (s.region_id != 0) {
							s.region_id = remap[s.region_id];
						}
					}
				}
			}
		}
	}
}

void Baker::_point_segment_error_xz_y(const ContourVert &p, const ContourVert &a, const ContourVert &b,
		u64 max_err_sq, u64 max_y_dev, bool &r_exceeds, u64 &r_xz_dist_sq_q12, u64 &r_y_err_q6) const {
	const i64 dx = static_cast<i64>(b.x) - a.x;
	const i64 dy = static_cast<i64>(b.y) - a.y;
	const i64 dz = static_cast<i64>(b.z) - a.z;
	const u64 len_sq = static_cast<u64>(dx * dx) + static_cast<u64>(dz * dz);

	if (len_sq == 0) {
		const i64 px = static_cast<i64>(p.x) - a.x;
		const i64 pz = static_cast<i64>(p.z) - a.z;
		const u64 d_sq = static_cast<u64>(px * px) + static_cast<u64>(pz * pz);
		const u64 y_err = Math::uabs64(static_cast<i64>(p.y) - a.y);
		r_exceeds = (d_sq > max_err_sq) || (y_err > max_y_dev);
		r_xz_dist_sq_q12 = d_sq << 12;
		r_y_err_q6 = y_err << 6;
		return;
	}

	const i64 apx = static_cast<i64>(p.x) - a.x;
	const i64 apz = static_cast<i64>(p.z) - a.z;
	const i64 dot = apx * dx + apz * dz;

	if (dot <= 0) {
		const u64 d_sq = static_cast<u64>(apx * apx) + static_cast<u64>(apz * apz);
		const u64 y_err = Math::uabs64(static_cast<i64>(p.y) - a.y);
		r_exceeds = (d_sq > max_err_sq) || (y_err > max_y_dev);
		r_xz_dist_sq_q12 = d_sq << 12;
		r_y_err_q6 = y_err << 6;
		return;
	}

	if (static_cast<u64>(dot) >= len_sq) {
		const i64 bpx = static_cast<i64>(p.x) - b.x;
		const i64 bpz = static_cast<i64>(p.z) - b.z;
		const u64 d_sq = static_cast<u64>(bpx * bpx) + static_cast<u64>(bpz * bpz);
		const u64 y_err = Math::uabs64(static_cast<i64>(p.y) - b.y);
		r_exceeds = (d_sq > max_err_sq) || (y_err > max_y_dev);
		r_xz_dist_sq_q12 = d_sq << 12;
		r_y_err_q6 = y_err << 6;
		return;
	}

	// Strictly inside (0, 1): exact 128-bit perpendicular XZ distance and projected Y error.
	const i64 cross = apx * dz - apz * dx;
	const u64 abs_c = Math::uabs64(cross);
	const Math::U128 cross_sq = Math::U128::mul_u64(abs_c, abs_c);
	const bool exceeds_xz = cross_sq > Math::U128::mul_u64(max_err_sq, len_sq);

	const i64 apy = static_cast<i64>(p.y) - a.y;
	const Math::U128 t1 = Math::U128::mul_u64(Math::uabs64(apy), len_sq);
	const Math::U128 t2 = Math::U128::mul_u64(static_cast<u64>(dot), Math::uabs64(dy));
	const bool neg1 = (apy < 0);
	const bool neg2 = (dy >= 0);
	const Math::U128 abs_y_num = (neg1 == neg2)
			? (t1 + t2)
			: ((t1 >= t2) ? (t1 - t2) : (t2 - t1));
	const bool exceeds_y = abs_y_num > Math::U128::mul_u64(max_y_dev, len_sq);

	r_exceeds = exceeds_xz || exceeds_y;
	r_xz_dist_sq_q12 = Math::_div_u128_u64((cross_sq << 12) + Math::U128::from_u64(len_sq >> 1), len_sq);
	r_y_err_q6 = Math::_div_u128_u64((abs_y_num << 6) + Math::U128::from_u64(len_sq >> 1), len_sq);
}

bool Baker::_tri_quality_xz(const IPoint3 &a, const IPoint3 &b, const IPoint3 &c, i64 sign,
		i64 &r_area2, u64 &r_wlen1_sq, u64 &r_wlen2_sq) const {
	const u64 lab_sq = IPoint3::dist_sq_xz(a, b);
	const u64 lbc_sq = IPoint3::dist_sq_xz(b, c);
	const u64 lca_sq = IPoint3::dist_sq_xz(c, a);
	if (lab_sq == 0 || lbc_sq == 0 || lca_sq == 0) {
		r_area2 = -1;
		r_wlen1_sq = 0;
		r_wlen2_sq = 0;
		return false;
	}

	const i64 area2 = IPoint3::cross_xz(a, b, c) * sign;
	if (area2 <= 0) {
		r_area2 = -1;
		r_wlen1_sq = 0;
		r_wlen2_sq = 0;
		return false;
	}

	const Math::U128 p0 = Math::U128::mul_u64(lab_sq, lbc_sq);
	const Math::U128 p1 = Math::U128::mul_u64(lbc_sq, lca_sq);
	const Math::U128 p2 = Math::U128::mul_u64(lca_sq, lab_sq);

	r_area2 = area2;
	if (p0 >= p1 && p0 >= p2) {
		r_wlen1_sq = lab_sq;
		r_wlen2_sq = lbc_sq;
	} else if (p1 >= p0 && p1 >= p2) {
		r_wlen1_sq = lbc_sq;
		r_wlen2_sq = lca_sq;
	} else {
		r_wlen1_sq = lca_sq;
		r_wlen2_sq = lab_sq;
	}
	return true;
}

bool Baker::_point_in_tri_xz(const IPoint3 &p, const IPoint3 &a, const IPoint3 &b, const IPoint3 &c, i64 sign) const {
	if (IPoint3::dist_sq_xz(a, b) == 0 || IPoint3::dist_sq_xz(b, c) == 0 || IPoint3::dist_sq_xz(c, a) == 0) {
		return false;
	}
	const i64 d1 = IPoint3::cross_xz(a, b, p) * sign;
	const i64 d2 = IPoint3::cross_xz(b, c, p) * sign;
	const i64 d3 = IPoint3::cross_xz(c, a, p) * sign;
	return (d1 >= 0) && (d2 >= 0) && (d3 >= 0);
}

void Baker::_triangulate_contour(const Vector<IPoint3> &verts, Vector<Tri> &out_tris) const {
	out_tris.clear();
	const u32 n = verts.size();
	if (n < 3) {
		return;
	}

	i64 area2 = 0;
	for (u32 i = 0; i < n; ++i) {
		const IPoint3 &a = verts[i];
		const IPoint3 &b = verts[(i + 1) % n];
		area2 += static_cast<i64>(a.x) * b.z - static_cast<i64>(b.x) * a.z;
	}
	if (area2 == 0) {
		return;
	}
	const i64 sign = (area2 > 0) ? 1 : -1;

	Vector<u32> rem;
	rem.resize(n);
	for (u32 i = 0; i < n; ++i) {
		rem[i] = i;
	}

	u32 guard = 0;
	const u32 max_iters = n * n + 4;

	while (rem.size() > 3 && guard++ < max_iters) {
		const u32 m = rem.size();
		bool has_best = false;
		i64 best_area2 = 0;
		u64 best_w1 = 0, best_w2 = 0;
		u64 best_diag_len_sq = UINT64_MAX;
		u32 best_ear_idx = UINT32_MAX;

		for (u32 i = 0; i < m; ++i) {
			const u32 i_prev = rem[(i + m - 1) % m];
			const u32 i_curr = rem[i];
			const u32 i_next = rem[(i + 1) % m];

			const IPoint3 &a = verts[i_prev];
			const IPoint3 &b = verts[i_curr];
			const IPoint3 &c = verts[i_next];

			i64 tri_a2 = 0;
			u64 tri_w1 = 0, tri_w2 = 0;
			if (!_tri_quality_xz(a, b, c, sign, tri_a2, tri_w1, tri_w2)) {
				continue;
			}

			const u64 diag_len_sq = IPoint3::dist_sq_xz(a, c);
			if (has_best) {
				if (diag_len_sq > best_diag_len_sq) {
					continue;
				}
				if (diag_len_sq == best_diag_len_sq) {
					const int cmp = Math::compare_sin_turn(tri_a2, tri_w1, tri_w2, best_area2, best_w1, best_w2);
					if (cmp <= 0) {
						continue;
					}
				}
			}

			bool contains_point = false;
			for (u32 j = 0; j < m; ++j) {
				const u32 idx = rem[j];
				if (idx == i_prev || idx == i_curr || idx == i_next) {
					continue;
				}
				if (_point_in_tri_xz(verts[idx], a, b, c, sign)) {
					contains_point = true;
					break;
				}
			}

			if (!contains_point) {
				has_best = true;
				best_area2 = tri_a2;
				best_w1 = tri_w1;
				best_w2 = tri_w2;
				best_diag_len_sq = diag_len_sq;
				best_ear_idx = i;
			}
		}

		if (best_ear_idx != UINT32_MAX) {
			const u32 i_prev = rem[(best_ear_idx + m - 1) % m];
			const u32 i_curr = rem[best_ear_idx];
			const u32 i_next = rem[(best_ear_idx + 1) % m];
			out_tris.push_back({ { i_prev, i_curr, i_next } });
			rem.remove(best_ear_idx);
		} else {
			u32 fallback_idx = UINT32_MAX;

			for (u32 i = 0; i < m; ++i) {
				const IPoint3 &a = verts[rem[(i + m - 1) % m]];
				const IPoint3 &b = verts[rem[i]];
				const IPoint3 &c = verts[rem[(i + 1) % m]];

				i64 tri_a2 = 0;
				u64 tri_w1 = 0, tri_w2 = 0;
				if (!_tri_quality_xz(a, b, c, sign, tri_a2, tri_w1, tri_w2)) {
					continue;
				}

				const u64 diag_len_sq = IPoint3::dist_sq_xz(a, c);
				if (has_best) {
					if (diag_len_sq > best_diag_len_sq) {
						continue;
					}
					if (diag_len_sq == best_diag_len_sq) {
						const int cmp = Math::compare_sin_turn(tri_a2, tri_w1, tri_w2, best_area2, best_w1, best_w2);
						if (cmp <= 0) {
							continue;
						}
					}
				}
			}
			if (fallback_idx != UINT32_MAX) {
				out_tris.push_back({ { rem[(fallback_idx + m - 1) % m], rem[fallback_idx], rem[(fallback_idx + 1) % m] } });
				rem.remove(fallback_idx);
			} else {
				break;
			}
		}
	}

	if (rem.size() == 3) {
		if (IPoint3::cross_xz(verts[rem[0]], verts[rem[1]], verts[rem[2]]) * sign > 0) {
			out_tris.push_back({ { rem[0], rem[1], rem[2] } });
		}
	}
}

void Baker::_flip_edges_delaunay(const Vector<IPoint3> &verts, Vector<Tri> &tris, i32 max_y_deviation_units) const {
	if (tris.size() < 2) {
		return;
	}

	i64 area2 = 0;
	for (u32 i = 0; i < verts.size(); ++i) {
		const IPoint3 &a = verts[i];
		const IPoint3 &b = verts[(i + 1) % verts.size()];
		area2 += static_cast<i64>(a.x) * b.z - static_cast<i64>(b.x) * a.z;
	}
	const i64 sign = (area2 > 0) ? 1 : -1;

	auto make_edge = [](u32 u, u32 v) -> u64 {
		return (static_cast<u64>(u) << 32) | static_cast<u64>(v);
	};

	struct EdgeHalf {
		u32 tri;
		u32 opp;
	};

	const u32 max_passes = tris.size() * 4;
	for (u32 pass = 0; pass < max_passes; ++pass) {
		bool flipped = false;

		std::unordered_map<u64, EdgeHalf> edge_map;
		edge_map.reserve(tris.size() * 3);
		for (u32 t = 0; t < tris.size(); ++t) {
			for (u32 k = 0; k < 3; ++k) {
				const u32 u = tris[t].v[k];
				const u32 v = tris[t].v[(k + 1) % 3];
				edge_map[make_edge(u, v)] = { t, (k + 2) % 3 };
			}
		}

		for (u32 t0 = 0; t0 < tris.size(); ++t0) {
			for (u32 k0 = 0; k0 < 3; ++k0) {
				const u32 u = tris[t0].v[k0];
				const u32 v = tris[t0].v[(k0 + 1) % 3];
				const u32 a = tris[t0].v[(k0 + 2) % 3];

				auto it = edge_map.find(make_edge(v, u));
				if (it == edge_map.end()) {
					continue;
				}
				const u32 t1 = it->second.tri;
				if (t1 <= t0) {
					continue;
				}
				const u32 d = tris[t1].v[it->second.opp];
				if (a == d) {
					continue;
				}

				i64 oa0 = 0, oa1 = 0, na0 = 0, na1 = 0;
				u64 ow1_0 = 0, ow2_0 = 0, ow1_1 = 0, ow2_1 = 0;
				u64 nw1_0 = 0, nw2_0 = 0, nw1_1 = 0, nw2_1 = 0;

				if (!_tri_quality_xz(verts[a], verts[u], verts[d], sign, na0, nw1_0, nw2_0) ||
						!_tri_quality_xz(verts[d], verts[v], verts[a], sign, na1, nw1_1, nw2_1)) {
					continue;
				}

				const bool old0_ok = _tri_quality_xz(verts[a], verts[u], verts[v], sign, oa0, ow1_0, ow2_0);
				const bool old1_ok = _tri_quality_xz(verts[d], verts[v], verts[u], sign, oa1, ow1_1, ow2_1);

				const bool use_new0 = Math::compare_sin_turn(na0, nw1_0, nw2_0, na1, nw1_1, nw2_1) <= 0;
				const i64 new_a2 = use_new0 ? na0 : na1;
				const u64 new_w1 = use_new0 ? nw1_0 : nw1_1;
				const u64 new_w2 = use_new0 ? nw2_0 : nw2_1;

				if (old0_ok && old1_ok) {
					const bool use_old0 = Math::compare_sin_turn(oa0, ow1_0, ow2_0, oa1, ow1_1, ow2_1) <= 0;
					const i64 old_a2 = use_old0 ? oa0 : oa1;
					const u64 old_w1 = use_old0 ? ow1_0 : ow1_1;
					const u64 old_w2 = use_old0 ? ow2_0 : ow2_1;

					const Math::U128 new_c_sq = Math::U128::mul_u64(static_cast<u64>(new_a2), static_cast<u64>(new_a2));
					const Math::U128 old_c_sq = Math::U128::mul_u64(static_cast<u64>(old_a2), static_cast<u64>(old_a2));
					const Math::U128 new_p = Math::U128::mul_u64(new_w1, new_w2);
					const Math::U128 old_p = Math::U128::mul_u64(old_w1, old_w2);

					// Require new_sin^2 * 65536 > old_sin^2 * 65538 (hysteresis against co-circular ping-pong).
					if (Math::mul_cmp_u128(new_c_sq << 16, old_p, (old_c_sq << 16) + (old_c_sq << 1), new_p) <= 0) {
						continue;
					}
				}

				const u32 quad[4] = { a, u, d, v };
				if (!PolyGeom::is_poly_coplanar_y(verts.ptr(), quad, 4, static_cast<u64>(max_y_deviation_units))) {
					continue;
				}

				tris[t0] = { { a, u, d } };
				tris[t1] = { { d, v, a } };
				flipped = true;
				break;
			}
			if (flipped) {
				break;
			}
		}

		if (!flipped) {
			break;
		}
	}
}

bool Baker::_is_poly_convex_xz(const Vector<u32> &poly, const Vector<IPoint3> &verts) const {
	const u32 n = poly.size();
	if (n < 3) {
		return false;
	}
	i64 area2 = 0;
	for (u32 i = 0; i < n; ++i) {
		const IPoint3 &a = verts[poly[i]];
		const IPoint3 &b = verts[poly[(i + 1) % n]];
		area2 += static_cast<i64>(a.x) * b.z - static_cast<i64>(b.x) * a.z;
	}
	if (area2 == 0) {
		return false;
	}
	const i64 sign = (area2 > 0) ? 1 : -1;

	for (u32 i = 0; i < n; ++i) {
		const IPoint3 &a = verts[poly[(i + n - 1) % n]];
		const IPoint3 &b = verts[poly[i]];
		const IPoint3 &c = verts[poly[(i + 1) % n]];

		const u64 lab_sq = IPoint3::dist_sq_xz(a, b);
		const u64 lbc_sq = IPoint3::dist_sq_xz(b, c);
		const i64 cross = IPoint3::cross_xz(a, b, c) * sign;
		if (!Math::sin_turn_greater_than(cross, lab_sq, lbc_sq, false, int_params_floor.min_sin_sq_q30)) {
			return false;
		}
	}
	return true;
}

bool Baker::_is_poly_coplanar(const Vector<u32> &poly, const Vector<IPoint3> &verts, i32 max_y_deviation_units) const {
	return PolyGeom::is_poly_coplanar_y(verts.ptr(), poly.ptr(), poly.size(), static_cast<u64>(MAX(0, max_y_deviation_units)));
}

void Baker::_merge_tris_to_convex_polys(const Vector<IPoint3> &verts, const Vector<Tri> &tris,
		u32 max_verts_per_poly, i32 max_y_deviation_units,
		Vector<Vector<u32>> &out_polys) const {
	out_polys.clear();
	if (tris.is_empty()) {
		return;
	}

	for (u32 i = 0; i < tris.size(); ++i) {
		Vector<u32> p;
		p.push_back(tris[i].v[0]);
		p.push_back(tris[i].v[1]);
		p.push_back(tris[i].v[2]);
		out_polys.push_back(p);
	}

	if (max_verts_per_poly <= 3) {
		return;
	}

	while (true) {
		bool found = false;
		u64 best_edge_len_sq = 0;
		u32 best_pa = UINT32_MAX, best_pb = UINT32_MAX;
		u32 best_ea = 0, best_eb = 0;

		for (u32 i = 0; i < out_polys.size(); ++i) {
			const Vector<u32> &pa = out_polys[i];
			for (u32 j = i + 1; j < out_polys.size(); ++j) {
				const Vector<u32> &pb = out_polys[j];
				if (pa.size() + pb.size() - 2 > max_verts_per_poly) {
					continue;
				}

				for (u32 ea = 0; ea < pa.size(); ++ea) {
					const u32 u = pa[ea];
					const u32 v = pa[(ea + 1) % pa.size()];

					for (u32 eb = 0; eb < pb.size(); ++eb) {
						if (pb[eb] == v && pb[(eb + 1) % pb.size()] == u) {
							const u64 len_sq = IPoint3::dist_sq_xz(verts[u], verts[v]);

							if (!found || len_sq > best_edge_len_sq) {
								Vector<u32> merged;
								for (u32 k = 1; k < pa.size(); ++k) {
									merged.push_back(pa[(ea + k) % pa.size()]);
								}
								for (u32 k = 1; k < pb.size(); ++k) {
									merged.push_back(pb[(eb + k) % pb.size()]);
								}

								if (_is_poly_convex_xz(merged, verts) &&
										_is_poly_coplanar(merged, verts, max_y_deviation_units)) {
									found = true;
									best_edge_len_sq = len_sq;
									best_pa = i;
									best_pb = j;
									best_ea = ea;
									best_eb = eb;
								}
							}
						}
					}
				}
			}
		}

		if (!found) {
			break;
		}

		const Vector<u32> &pa = out_polys[best_pa];
		const Vector<u32> &pb = out_polys[best_pb];
		Vector<u32> merged;
		for (u32 k = 1; k < pa.size(); ++k) {
			merged.push_back(pa[(best_ea + k) % pa.size()]);
		}
		for (u32 k = 1; k < pb.size(); ++k) {
			merged.push_back(pb[(best_eb + k) % pb.size()]);
		}

		out_polys[best_pa] = merged;
		out_polys.remove(best_pb);
	}
}

u32 Baker::_get_or_add_welded_vertex(NavMeshData &mesh, std::unordered_map<WeldKey, u32, WeldKeyHash> &weld_map,
		const IPoint3 &pt) const {
	const WeldKey key{ pt.x, pt.y, pt.z };
	auto it = weld_map.find(key);
	if (it != weld_map.end()) {
		return it->second;
	}

	const u32 new_idx = mesh.vertices.size();
	mesh.vertices.push_back(pt);
	weld_map.insert({ key, new_idx });
	return new_idx;
}

void Baker::_build_tile_polygons(NavMeshData &out_mesh,
		std::unordered_map<WeldKey, u32, WeldKeyHash> &weld_map,
		i32 tile_core_origin_x, i32 tile_core_origin_z,
		u32 max_verts_per_poly, i32 max_y_deviation_units) const {
	Vector<IPoint3> c_pts;
	Vector<Tri> tris;
	Vector<Vector<u32>> local_polys;

	for (u32 c = 0; c < contours.size(); ++c) {
		const Vector<ContourVert> &cverts = contours[c].verts;
		if (cverts.size() < 3) {
			continue;
		}

		c_pts.resize(cverts.size());
		for (u32 k = 0; k < cverts.size(); ++k) {
			c_pts[k] = IPoint3(cverts[k].x, cverts[k].y, cverts[k].z);
		}

		_triangulate_contour(c_pts, tris);
		_flip_edges_delaunay(c_pts, tris, max_y_deviation_units);
		_merge_tris_to_convex_polys(c_pts, tris, max_verts_per_poly, max_y_deviation_units, local_polys);

		for (u32 p = 0; p < local_polys.size(); ++p) {
			const Vector<u32> &poly = local_polys[p];
			if (poly.size() < 3) {
				continue;
			}

			const u32 first_index = out_mesh.poly_verts.size();
			const u32 cvert_count = cverts.size();

			// Reverse order (k from poly.size()-1 down to 0) so output is CW for Godot 3.x.
			for (u32 k = poly.size(); k > 0; --k) {
				const u32 c_curr = poly[k - 1];
				const u32 c_next = poly[(k >= 2) ? (k - 2) : (poly.size() - 1)];

				const u8 eflag = (c_curr == ((c_next + 1) % cvert_count)) ? cverts[c_curr].edge_flags : 0;

				const ContourVert &cv = cverts[c_curr];
				const IPoint3 world_pt(
						tile_core_origin_x + cv.x,
						cv.y,
						tile_core_origin_z + cv.z);
				const u32 v_idx = _get_or_add_welded_vertex(out_mesh, weld_map, world_pt);

				if (out_mesh.poly_verts.size() == first_index || out_mesh.poly_verts[out_mesh.poly_verts.size() - 1].vert != v_idx) {
					out_mesh.poly_verts.push_back({ v_idx, eflag });
				} else {
					out_mesh.poly_verts[out_mesh.poly_verts.size() - 1].edge_flags = eflag;
				}
			}

			u32 num_indices = out_mesh.poly_verts.size() - first_index;
			if (num_indices > 1 && out_mesh.poly_verts[out_mesh.poly_verts.size() - 1].vert == out_mesh.poly_verts[first_index].vert) {
				out_mesh.poly_verts.remove(out_mesh.poly_verts.size() - 1);
				num_indices--;
			}

			i64 area2 = 0;
			if (num_indices >= 3) {
				for (u32 k = 0; k < num_indices; ++k) {
					const IPoint3 &a = out_mesh.vertices[out_mesh.poly_verts[first_index + k].vert];
					const IPoint3 &b = out_mesh.vertices[out_mesh.poly_verts[first_index + ((k + 1) % num_indices)].vert];
					area2 += static_cast<i64>(a.x) * b.z - static_cast<i64>(b.x) * a.z;
				}
			}

			if (num_indices >= 3 && area2 > 0) {
				NavPoly nav_poly;
				nav_poly.first_index = first_index;
				nav_poly.num_indices = num_indices;
				out_mesh.polys.push_back(nav_poly);
			} else {
				out_mesh.poly_verts.resize(first_index);
			}
		}
	}
}

void Baker::_simplify_contour(RegionContour &contour, i32 max_error_units, i32 max_y_deviation_units, i32 max_edge_len_units) {
	const u32 n = contour.verts.size();
	if (n <= 3) {
		return;
	}

	const i32 tile_w = data.tile_width_units;

	Vector<bool> keep;
	keep.resize(n);
	for (u32 i = 0; i < n; ++i) {
		keep[i] = false;
	}

	// 1. Always keep mandatory anchor vertices:
	//    - Where neighbor_reg or edge_flags changes (portal / wall-to-ledge start/end)
	//    - Non-collinear vertices sitting on the tile boundary (ensures seamless tile stitching)
	u32 anchor_count = 0;
	for (u32 i = 0; i < n; ++i) {
		const u32 prev = (i + n - 1) % n;
		const ContourVert &v = contour.verts[i];
		const ContourVert &v_prev = contour.verts[prev];
		const ContourVert &v_next = contour.verts[(i + 1) % n];

		const bool portal_change = (v.neighbor_reg != v_next.neighbor_reg) || (v.edge_flags != v_next.edge_flags);

		const bool on_x0 = (v.x <= 0) && (v_prev.x <= 0) && (v_next.x <= 0);
		const bool on_x1 = (v.x >= tile_w) && (v_prev.x >= tile_w) && (v_next.x >= tile_w);
		const bool on_z0 = (v.z <= 0) && (v_prev.z <= 0) && (v_next.z <= 0);
		const bool on_z1 = (v.z >= tile_w) && (v_prev.z >= tile_w) && (v_next.z >= tile_w);
		const bool collinear_tile_edge = on_x0 || on_x1 || on_z0 || on_z1;
		const bool on_tile_edge = (v.x <= 0 || v.x >= tile_w || v.z <= 0 || v.z >= tile_w) && !collinear_tile_edge;

		if (portal_change || on_tile_edge) {
			keep[i] = true;
			anchor_count++;
		}
	}

	if (anchor_count < 2) {
		u32 min_i = 0, max_i = 0;
		for (u32 i = 1; i < n; ++i) {
			if (contour.verts[i].x < contour.verts[min_i].x ||
					(contour.verts[i].x == contour.verts[min_i].x && contour.verts[i].z < contour.verts[min_i].z)) {
				min_i = i;
			}
			if (contour.verts[i].x > contour.verts[max_i].x ||
					(contour.verts[i].x == contour.verts[max_i].x && contour.verts[i].z > contour.verts[max_i].z)) {
				max_i = i;
			}
		}
		keep[min_i] = true;
		keep[max_i] = true;
	}

	// 2. Iterative RDP subdivision between consecutive kept anchors.
	auto less_cv = [](const ContourVert &a, const ContourVert &b) -> bool {
		if (a.x != b.x) {
			return a.x < b.x;
		}
		if (a.z != b.z) {
			return a.z < b.z;
		}
		return a.y < b.y;
	};

	const u64 max_err = static_cast<u64>(MAX(1, max_error_units));
	const u64 max_y = static_cast<u64>(MAX(1, max_y_deviation_units));
	const u64 max_err_sq = max_err * max_err;
	const u64 max_y_sq = max_y * max_y;

	bool added = true;
	while (added) {
		added = false;
		u32 i = 0;
		while (i < n && !keep[i]) {
			++i;
		}
		const u32 first_anchor = i;

		u32 curr = first_anchor;
		do {
			u32 next = (curr + 1) % n;
			while (!keep[next]) {
				next = (next + 1) % n;
			}

			const bool flip = !less_cv(contour.verts[curr], contour.verts[next]);
			const ContourVert &seg_a = flip ? contour.verts[next] : contour.verts[curr];
			const ContourVert &seg_b = flip ? contour.verts[curr] : contour.verts[next];

			bool any_exceeds = false;
			u64 best_num = 0;
			u64 best_den = 1;
			u32 worst_idx = UINT32_MAX;

			for (u32 k = (curr + 1) % n; k != next; k = (k + 1) % n) {
				bool k_exceeds = false;
				u64 xz_q12 = 0;
				u64 y_q6 = 0;
				_point_segment_error_xz_y(contour.verts[k], seg_a, seg_b, max_err_sq, max_y, k_exceeds, xz_q12, y_q6);
				if (!k_exceeds) {
					continue;
				}
				any_exceeds = true;

				const u64 y_sq_q12 = y_q6 * y_q6;
				const bool use_y = Math::mul_cmp_u128(
										   Math::U128::from_u64(y_sq_q12), Math::U128::from_u64(max_err_sq),
										   Math::U128::from_u64(xz_q12), Math::U128::from_u64(max_y_sq)) > 0;
				const u64 k_num = use_y ? y_sq_q12 : xz_q12;
				const u64 k_den = use_y ? max_y_sq : max_err_sq;

				const int cmp = (worst_idx == UINT32_MAX) ? 1 : Math::mul_cmp_u128(Math::U128::from_u64(k_num), Math::U128::from_u64(best_den), Math::U128::from_u64(best_num), Math::U128::from_u64(k_den));
				if (cmp > 0 || (cmp == 0 && less_cv(contour.verts[k], contour.verts[worst_idx]))) {
					best_num = k_num;
					best_den = k_den;
					worst_idx = k;
				}
			}

			if (any_exceeds && worst_idx != UINT32_MAX) {
				keep[worst_idx] = true;
				added = true;
			}

			curr = next;
		} while (curr != first_anchor);
	}

	// 2b. Optional: subdivide overly long outer wall edges to prevent long triangle fans to curves.
	if (max_edge_len_units > 0) {
		const u64 max_edge_len_sq = static_cast<u64>(max_edge_len_units) * static_cast<u64>(max_edge_len_units);

		added = true;
		while (added) {
			added = false;
			u32 i = 0;
			while (i < n && !keep[i]) {
				++i;
			}
			const u32 first_anchor = i;

			u32 curr = first_anchor;
			do {
				u32 next = (curr + 1) % n;
				while (!keep[next]) {
					next = (next + 1) % n;
				}

				if (contour.verts[next].neighbor_reg == 0) {
					const ContourVert &a = contour.verts[curr];
					const ContourVert &b = contour.verts[next];
					const bool on_tile_border =
							(a.x <= 0 && b.x <= 0) || (a.x >= tile_w && b.x >= tile_w) ||
							(a.z <= 0 && b.z <= 0) || (a.z >= tile_w && b.z >= tile_w);

					if (!on_tile_border) {
						const i64 dx = static_cast<i64>(b.x) - a.x;
						const i64 dz = static_cast<i64>(b.z) - a.z;
						const u64 len_sq = static_cast<u64>(dx * dx) + static_cast<u64>(dz * dz);

						if (len_sq > max_edge_len_sq) {
							const i64 sum_x = static_cast<i64>(a.x) + b.x;
							const i64 sum_z = static_cast<i64>(a.z) + b.z;
							u64 best_d_sq = UINT64_MAX;
							u32 best_idx = UINT32_MAX;

							for (u32 k = (curr + 1) % n; k != next; k = (k + 1) % n) {
								const i64 kx = 2 * static_cast<i64>(contour.verts[k].x) - sum_x;
								const i64 kz = 2 * static_cast<i64>(contour.verts[k].z) - sum_z;
								const u64 d_sq = static_cast<u64>(kx * kx) + static_cast<u64>(kz * kz);
								if (d_sq < best_d_sq) {
									best_d_sq = d_sq;
									best_idx = k;
								}
							}

							if (best_idx != UINT32_MAX) {
								keep[best_idx] = true;
								added = true;
							}
						}
					}
				}

				curr = next;
			} while (curr != first_anchor);
		}
	}

	// 3. Compact kept vertices in-place.
	Vector<ContourVert> simplified;
	for (u32 i = 0; i < n; ++i) {
		if (keep[i]) {
			simplified.push_back(contour.verts[i]);
		}
	}

	if (simplified.size() < 3 && simplified.size() >= 2) {
		u64 best_score = 0;
		u32 best_idx = UINT32_MAX;
		bool best_is_wall = false;
		for (u32 i = 0; i < n; ++i) {
			if (keep[i]) {
				continue;
			}
			const bool is_wall = (contour.verts[i].neighbor_reg == 0);
			if (best_is_wall && !is_wall) {
				continue;
			}
			bool dummy_ex = false;
			u64 xz_q12 = 0, y_q6 = 0;
			_point_segment_error_xz_y(contour.verts[i], simplified[0], simplified[1], max_err_sq, max_y, dummy_ex, xz_q12, y_q6);
			const u64 score = xz_q12 + y_q6 * y_q6;
			if (best_idx == UINT32_MAX || is_wall != best_is_wall || score > best_score) {
				best_score = score;
				best_idx = i;
				best_is_wall = is_wall;
			}
		}
		if (best_idx != UINT32_MAX) {
			keep[best_idx] = true;
			simplified.clear();
			for (u32 i = 0; i < n; ++i) {
				if (keep[i]) {
					simplified.push_back(contour.verts[i]);
				}
			}
		}
	}

	if (simplified.size() >= 3) {
		contour.verts = simplified;
	}
}

bool Baker::_is_jump_down_edge(u32 p_span_idx, u32 p_x, u32 p_z, int p_cw_dir) const {
	constexpr u32 grid_dim = 192;
	constexpr int CW_TO_CON[4] = { 0, 3, 1, 2 };
	constexpr int CW_DX[4] = { -1, 0, 1, 0 };
	constexpr int CW_DZ[4] = { 0, 1, 0, -1 };

	const int con_dir = CW_TO_CON[p_cw_dir];
	const int step_dx = CW_DX[p_cw_dir];
	const int step_dz = CW_DZ[p_cw_dir];

	u32 edge_idx = p_span_idx;
	int ex = static_cast<int>(p_x);
	int ez = static_cast<int>(p_z);

	if (parameters.erode_ledges) {
		const u32 max_steps = static_cast<u32>((int_params_floor.agent_radius_units + int_params_floor.voxel_size_units - 1) / int_params_floor.voxel_size_units) + 2;
		u32 steps = 0;
		while (open_spans[edge_idx].con[con_dir] != UINT32_MAX && steps < max_steps) {
			const u32 next_idx = open_spans[edge_idx].con[con_dir];
			if (!open_spans[next_idx].eroded) {
				return false;
			}
			edge_idx = next_idx;
			ex += step_dx;
			ez += step_dz;
			steps++;
		}
	}

	const OpenSpan &edge_span = open_spans[edge_idx];
	if (edge_span.con[con_dir] != UINT32_MAX) {
		return false;
	}

	const int nx = ex + step_dx;
	const int nz = ez + step_dz;
	if (nx < 0 || nx >= static_cast<int>(grid_dim) ||
			nz < 0 || nz >= static_cast<int>(grid_dim)) {
		return false;
	}

	// 1. Reject if a wall or overhang blocks the agent's body at the edge.
	const Line &nl = voxels.get_line(static_cast<u32>(nz) * grid_dim + static_cast<u32>(nx));
	const i64 body_min = static_cast<i64>(edge_span.y) + int_params_floor.wall_eps_units;
	const i64 body_max = static_cast<i64>(edge_span.y) + int_params_floor.agent_height_units;
	for (u32 k = 0; k < nl.spans.size(); ++k) {
		const LSpan &ns = nl.spans[k];
		if (static_cast<i64>(ns.y_max) > body_min && static_cast<i64>(ns.y_min) < body_max) {
			return false;
		}
	}

	// 2. Require a walkable landing surface below (check 1..2 voxels out to handle sloped box sides).
	for (int probe = 1; probe <= 2; ++probe) {
		const int px = ex + step_dx * probe;
		const int pz = ez + step_dz * probe;
		if (px < 0 || px >= static_cast<int>(grid_dim) ||
				pz < 0 || pz >= static_cast<int>(grid_dim)) {
			break;
		}
		const OpenCell &pcell = open_cells[static_cast<u32>(pz) * grid_dim + static_cast<u32>(px)];
		for (u32 j = 0; j < pcell.count; ++j) {
			const OpenSpan &landing = open_spans[pcell.index + j];
			const i64 drop = static_cast<i64>(edge_span.y) - landing.y;
			if (drop > int_params_floor.max_climb_units &&
					(int_params_floor.max_drop_height_units <= 0 || drop <= int_params_floor.max_drop_height_units)) {
				return true;
			}
		}
	}

	return false;
}

void Baker::_trace_region_contours(Vector<RegionContour> &out_contours, bool p_mark_jump_down) {
	const u32 grid_dim = 192;
	constexpr u32 CORE_MIN = 32;
	constexpr u32 CORE_MAX = 160;
	const i32 V = int_params_floor.voxel_size_units;

	// Clockwise mapping into OpenSpan::con indices: 0=(-X), 3=(+Z), 1=(+X), 2=(-Z)
	constexpr int CW_TO_CON[4] = { 0, 3, 1, 2 };
	constexpr int CW_DX[4] = { -1, 0, 1, 0 };
	constexpr int CW_DZ[4] = { 0, 1, 0, -1 };
	constexpr int CORNER_DX[4] = { 0, 1, 1, 0 };
	constexpr int CORNER_DZ[4] = { 1, 1, 0, 0 };

	Vector<bool> region_done;
	region_done.resize(open_spans.size() + 1);
	for (u32 i = 0; i < region_done.size(); ++i) {
		region_done[i] = false;
	}

	out_contours.clear();

	for (u32 z = CORE_MIN; z < CORE_MAX; ++z) {
		for (u32 x = CORE_MIN; x < CORE_MAX; ++x) {
			const OpenCell &cell = open_cells[z * grid_dim + x];

			for (u32 i = 0; i < cell.count; ++i) {
				const u32 start_idx = cell.index + i;
				const OpenSpan &start_span = open_spans[start_idx];
				const u16 reg = start_span.region_id;

				if (reg == 0 || region_done[reg]) {
					continue;
				}

				int start_cw = -1;
				for (int d = 0; d < 4; ++d) {
					const u32 n_idx = start_span.con[CW_TO_CON[d]];
					const u16 n_reg = (n_idx != UINT32_MAX) ? open_spans[n_idx].region_id : 0;
					if (n_reg != reg) {
						start_cw = d;
						break;
					}
				}
				if (start_cw == -1) {
					continue;
				}

				region_done[reg] = true;

				RegionContour contour;
				contour.region_id = reg;

				u32 curr_idx = start_idx;
				u32 curr_x = x;
				u32 curr_z = z;
				int cw_dir = start_cw;

				do {
					const OpenSpan &curr_span = open_spans[curr_idx];
					const u32 n_idx = curr_span.con[CW_TO_CON[cw_dir]];
					const u16 n_reg = (n_idx != UINT32_MAX) ? open_spans[n_idx].region_id : 0;

					if (n_reg != reg) {
						ContourVert v;
						v.x = (static_cast<i32>(curr_x) - static_cast<i32>(CORE_MIN) + CORNER_DX[cw_dir]) * V;
						v.z = (static_cast<i32>(curr_z) - static_cast<i32>(CORE_MIN) + CORNER_DZ[cw_dir]) * V;

						const int dir_a = CW_TO_CON[cw_dir];
						const int dir_b = CW_TO_CON[(cw_dir + 1) & 3];

						i32 corner_y = curr_span.y;
						const u32 n_a = curr_span.con[dir_a];
						if (n_a != UINT32_MAX) {
							corner_y = MAX(corner_y, open_spans[n_a].y);
							const u32 n_ab = open_spans[n_a].con[dir_b];
							if (n_ab != UINT32_MAX) {
								corner_y = MAX(corner_y, open_spans[n_ab].y);
							}
						}
						const u32 n_b = curr_span.con[dir_b];
						if (n_b != UINT32_MAX) {
							corner_y = MAX(corner_y, open_spans[n_b].y);
							const u32 n_ba = open_spans[n_b].con[dir_a];
							if (n_ba != UINT32_MAX) {
								corner_y = MAX(corner_y, open_spans[n_ba].y);
							}
						}
						v.y = corner_y;
						v.neighbor_reg = n_reg;

						v.edge_flags = 0;
						if (p_mark_jump_down && n_reg == 0 && _is_jump_down_edge(curr_idx, curr_x, curr_z, cw_dir)) {
							v.edge_flags |= EDGE_JUMP_DOWN;
						}

						contour.verts.push_back(v);
						cw_dir = (cw_dir + 1) & 3;
					} else {
						curr_idx = n_idx;
						curr_x += CW_DX[cw_dir];
						curr_z += CW_DZ[cw_dir];
						cw_dir = (cw_dir + 3) & 3;
					}
				} while (curr_idx != start_idx || cw_dir != start_cw);

				if (contour.verts.size() >= 3) {
					out_contours.push_back(contour);
				}
			}
		}
	}
}

void Baker::_erode_walkable_area(i32 erode_radius_milli, i32 agent_height_units, i32 wall_eps_units, bool is_ceiling) {
	const u32 count = open_spans.size();

	for (u32 i = 0; i < count; ++i) {
		open_spans[i].eroded = false;
	}

	if (is_ceiling || erode_radius_milli <= 0) {
		return;
	}

	Vector<i32> dist_grid;
	dist_grid.resize(count);
	for (u32 i = 0; i < count; ++i) {
		dist_grid[i] = INT32_MAX;
	}

	Vector<ErodeNode> queue;
	u32 head = 0;

	const u32 grid_dim = 192;
	constexpr int dx[4] = { -1, 1, 0, 0 };
	constexpr int dz[4] = { 0, 0, -1, 1 };
	const bool erode_ledges = parameters.erode_ledges;

	// 1. Seed queue with boundary spans (walls/overhangs always; ledges only if erode_ledges is true).
	for (u32 z = 0; z < grid_dim; ++z) {
		for (u32 x = 0; x < grid_dim; ++x) {
			const OpenCell &cell = open_cells[z * grid_dim + x];
			for (u32 c = 0; c < cell.count; ++c) {
				const u32 i = cell.index + c;
				const OpenSpan &s = open_spans[i];

				bool is_boundary = false;
				for (int dir = 0; dir < 4; ++dir) {
					if (s.con[dir] != UINT32_MAX) {
						continue;
					}
					if (erode_ledges) {
						is_boundary = true;
						break;
					}

					const int nx = static_cast<int>(x) + dx[dir];
					const int nz = static_cast<int>(z) + dz[dir];
					if (nx < 0 || nx >= static_cast<int>(grid_dim) ||
							nz < 0 || nz >= static_cast<int>(grid_dim)) {
						continue;
					}

					const Line &nl = voxels.get_line(static_cast<u32>(nz) * grid_dim + static_cast<u32>(nx));
					const i64 body_min = static_cast<i64>(s.y) + wall_eps_units;
					const i64 body_max = static_cast<i64>(s.y) + agent_height_units;

					for (u32 k = 0; k < nl.spans.size(); ++k) {
						const LSpan &ns = nl.spans[k];
						if (static_cast<i64>(ns.y_max) > body_min && static_cast<i64>(ns.y_min) < body_max) {
							is_boundary = true;
							break;
						}
					}
					if (is_boundary) {
						break;
					}
				}

				if (is_boundary) {
					dist_grid[i] = 0;
					open_spans[i].eroded = true;
					queue.push_back({ i, 0 });
				}
			}
		}
	}

	// 2. Expand inward using cardinal (1000) and diagonal (1414) steps in milli-voxels.
	while (head < queue.size()) {
		const ErodeNode curr = queue[head++];
		if (curr.dist > dist_grid[curr.span_idx]) {
			continue;
		}

		const OpenSpan &s = open_spans[curr.span_idx];

		for (int dir = 0; dir < 4; ++dir) {
			const u32 n_idx = s.con[dir];
			if (n_idx == UINT32_MAX) {
				continue;
			}

			const i32 ndist = curr.dist + ERODE_UNIT;
			if (ndist < erode_radius_milli && ndist < dist_grid[n_idx]) {
				dist_grid[n_idx] = ndist;
				open_spans[n_idx].eroded = true;
				queue.push_back({ n_idx, ndist });
			}

			const int perp_a = (dir < 2) ? 2 : 0;
			const int perp_b = (dir < 2) ? 3 : 1;
			const int perps[2] = { perp_a, perp_b };

			for (int p : perps) {
				const u32 diag_idx = open_spans[n_idx].con[p];
				if (diag_idx == UINT32_MAX) {
					continue;
				}

				const i32 ddist = curr.dist + ERODE_DIAG;
				if (ddist < erode_radius_milli && ddist < dist_grid[diag_idx]) {
					dist_grid[diag_idx] = ddist;
					open_spans[diag_idx].eroded = true;
					queue.push_back({ diag_idx, ddist });
				}
			}
		}
	}
}

void Baker::_build_regions_monotone() {
	const u32 grid_dim = 192;
	constexpr u32 CORE_MIN = 32;
	constexpr u32 CORE_MAX = 160;

	u16 next_region_id = 1;

	for (u32 z = CORE_MIN; z < CORE_MAX; ++z) {
		for (u32 x = CORE_MIN; x < CORE_MAX; ++x) {
			const OpenCell &cell = open_cells[z * grid_dim + x];

			for (u32 i = 0; i < cell.count; ++i) {
				const u32 span_idx = cell.index + i;
				OpenSpan &span = open_spans[span_idx];

				if (span.eroded || span.region_id != 0) {
					continue;
				}

				Vector<u32> run_spans;
				u32 curr_idx = span_idx;
				u32 curr_x = x;
				while (curr_idx != UINT32_MAX && curr_x < CORE_MAX) {
					OpenSpan &s = open_spans[curr_idx];
					if (s.eroded || s.region_id != 0) {
						break;
					}
					run_spans.push_back(curr_idx);
					curr_idx = s.con[1];
					curr_x++;
				}

				u16 candidate_region = 0;
				bool can_merge = true;

				for (u32 k = 0; k < run_spans.size(); ++k) {
					const u32 south_idx = open_spans[run_spans[k]].con[2];
					if (south_idx != UINT32_MAX && !open_spans[south_idx].eroded) {
						const u16 south_reg = open_spans[south_idx].region_id;
						if (south_reg != 0) {
							if (candidate_region == 0) {
								candidate_region = south_reg;
							} else if (candidate_region != south_reg) {
								can_merge = false;
								break;
							}
						}
					}
				}

				if (can_merge && candidate_region != 0 && z > 0) {
					for (u32 px = 0; px < grid_dim; ++px) {
						const OpenCell &pcell = open_cells[(z - 1) * grid_dim + px];
						for (u32 pi = 0; pi < pcell.count; ++pi) {
							const u32 p_idx = pcell.index + pi;
							const OpenSpan &pspan = open_spans[p_idx];
							if (pspan.region_id == candidate_region) {
								const u32 north_idx = pspan.con[3];
								if (north_idx != UINT32_MAX && !open_spans[north_idx].eroded) {
									bool in_run = false;
									for (u32 k = 0; k < run_spans.size(); ++k) {
										if (run_spans[k] == north_idx) {
											in_run = true;
											break;
										}
									}
									if (!in_run) {
										can_merge = false;
										break;
									}
								}
							}
						}
						if (!can_merge) {
							break;
						}
					}
				}

				const u16 assigned_id = (can_merge && candidate_region != 0)
						? candidate_region
						: next_region_id++;

				for (u32 k = 0; k < run_spans.size(); ++k) {
					open_spans[run_spans[k]].region_id = assigned_id;
				}
			}
		}
	}
}

void Baker::_link_open_spans(i32 agent_height_units, i32 agent_max_climb_units) {
	const u32 grid_dim = 192;
	constexpr int dx[4] = { -1, 1, 0, 0 };
	constexpr int dz[4] = { 0, 0, -1, 1 };

	for (u32 z = 0; z < grid_dim; ++z) {
		for (u32 x = 0; x < grid_dim; ++x) {
			const OpenCell &cell = open_cells[z * grid_dim + x];

			for (u32 i = 0; i < cell.count; ++i) {
				const u32 span_idx = cell.index + i;
				OpenSpan &span = open_spans[span_idx];
				const i64 span_ceil = (span.height == OpenSpan::OPEN_SKY) ? INT64_MAX : (static_cast<i64>(span.y) + span.height);

				for (int dir = 0; dir < 4; ++dir) {
					const int nx = static_cast<int>(x) + dx[dir];
					const int nz = static_cast<int>(z) + dz[dir];

					if (nx < 0 || nx >= static_cast<int>(grid_dim) ||
							nz < 0 || nz >= static_cast<int>(grid_dim)) {
						continue;
					}

					const OpenCell &ncell = open_cells[nz * grid_dim + nx];
					u64 best_dy = UINT64_MAX;
					u32 best_neighbor = UINT32_MAX;

					for (u32 j = 0; j < ncell.count; ++j) {
						const u32 n_idx = ncell.index + j;
						const OpenSpan &nspan = open_spans[n_idx];

						const u64 dy = Math::uabs64(static_cast<i64>(nspan.y) - span.y);
						if (dy > static_cast<u64>(agent_max_climb_units)) {
							continue;
						}

						const i64 nspan_ceil = (nspan.height == OpenSpan::OPEN_SKY) ? INT64_MAX : (static_cast<i64>(nspan.y) + nspan.height);
						const i64 gap_bottom = MAX(static_cast<i64>(span.y), static_cast<i64>(nspan.y));
						const i64 gap_top = MIN(span_ceil, nspan_ceil);

						if (gap_top == INT64_MAX || (gap_top - gap_bottom) >= static_cast<i64>(agent_height_units)) {
							if (dy < best_dy) {
								best_dy = dy;
								best_neighbor = n_idx;
							}
						}
					}

					span.con[dir] = best_neighbor;
				}
			}
		}
	}
}

void Baker::_build_open_spans(i32 agent_height_units, bool is_ceiling) {
	const u32 grid_dim = 192;
	open_cells.resize(grid_dim * grid_dim);
	open_spans.clear();

	for (u32 z = 0; z < grid_dim; ++z) {
		for (u32 x = 0; x < grid_dim; ++x) {
			const u32 line_id = z * grid_dim + x;
			const Line &l = voxels.get_line(line_id);
			OpenCell &cell = open_cells[line_id];

			cell.index = open_spans.size();
			cell.count = 0;

			const u32 solid_count = l.spans.size();
			for (u32 i = 0; i < solid_count; ++i) {
				const LSpan &span = l.spans[i];

				if (is_ceiling) {
					if (!span.walkable_bottom) {
						continue;
					}
					const i32 ceil_y = span.y_min;
					const i64 clearance = (i > 0) ? (static_cast<i64>(ceil_y) - l.spans[i - 1].y_max) : INT64_MAX;
					if (clearance < agent_height_units) {
						continue;
					}

					OpenSpan os;
					os.y = -ceil_y; // Flip into +Y space
					os.height = (clearance >= OpenSpan::OPEN_SKY) ? OpenSpan::OPEN_SKY : static_cast<i32>(clearance);
					open_spans.push_back(os);
					cell.count++;
				} else {
					if (!span.walkable_top) {
						continue;
					}
					const i32 floor_y = span.y_max;
					const i64 clearance = (i + 1 < solid_count) ? (static_cast<i64>(l.spans[i + 1].y_min) - floor_y) : INT64_MAX;
					if (clearance < agent_height_units) {
						continue;
					}

					OpenSpan os;
					os.y = floor_y;
					os.height = (clearance >= OpenSpan::OPEN_SKY) ? OpenSpan::OPEN_SKY : static_cast<i32>(clearance);
					open_spans.push_back(os);
					cell.count++;
				}
			}
		}
	}
}

void Baker::_bake_tile(Tile &r_tile, Span<u32> p_indices, const Vector<IPoint3> &p_qverts, Span<u8> p_tri_flags) {
	IPoint3 c[3];

	for (u32 n = 0; n < r_tile.tris.size(); n++) {
		u32 tri_id = r_tile.tris[n];
		const u32 *inds = p_indices.ptr() + (tri_id * 3);

		c[0] = p_qverts[*inds++];
		c[1] = p_qverts[*inds++];
		c[2] = p_qverts[*inds++];

		const u8 tri_flags = (p_tri_flags.size() > 0) ? p_tri_flags[tri_id] : TRI_NONE;
		_bake_tri(r_tile, c, tri_flags);
	}

	const i32 merge_eps = int_params_floor.merge_eps_units;
	for (u32 l = 0; l < NUM_VOXELS; l++) {
		_consolidate_spans(l, merge_eps);
	}
}

void Baker::_bake_tri(Tile &r_tile, const IPoint3 p_c[3], u8 p_tri_flags) {
	const IPoint2 tri_min(
			MIN(p_c[0].x, MIN(p_c[1].x, p_c[2].x)),
			MIN(p_c[0].z, MIN(p_c[1].z, p_c[2].z)));
	const IPoint2 tri_max(
			MAX(p_c[0].x, MAX(p_c[1].x, p_c[2].x)),
			MAX(p_c[0].z, MAX(p_c[1].z, p_c[2].z)));

	if (!r_tile.expanded_rect.intersects_inclusive_rect(tri_min, tri_max)) {
		return;
	}

	// Shift XZ into tile-expanded-origin integer space; keep Y in quantized world integer units.
	IPoint3 c[3];
	for (u32 n = 0; n < 3; n++) {
		c[n].x = p_c[n].x - r_tile.expanded_rect.position.x;
		c[n].y = p_c[n].y;
		c[n].z = p_c[n].z - r_tile.expanded_rect.position.y;
	}

	const i64 min_x = MIN(c[0].x, MIN(c[1].x, c[2].x));
	const i64 max_x = MAX(c[0].x, MAX(c[1].x, c[2].x));
	const i64 min_z = MIN(c[0].z, MIN(c[1].z, c[2].z));
	const i64 max_z = MAX(c[0].z, MAX(c[1].z, c[2].z));

	const i64 V = int_params_floor.voxel_size_units;
	const i64 bx0 = CLAMP(_floor_div(min_x, V), static_cast<i64>(0), static_cast<i64>(WIDTH_VOXELS));
	const i64 bx1 = CLAMP(_floor_div(max_x, V) + 1, static_cast<i64>(0), static_cast<i64>(WIDTH_VOXELS));
	const i64 bz0 = CLAMP(_floor_div(min_z, V), static_cast<i64>(0), static_cast<i64>(WIDTH_VOXELS));
	const i64 bz1 = CLAMP(_floor_div(max_z, V) + 1, static_cast<i64>(0), static_cast<i64>(WIDTH_VOXELS));

	if (bx0 >= bx1 || bz0 >= bz1) {
		return;
	}

	const TriVoxelCache tri = prepare_tri_cache(c, p_tri_flags);

	for (u32 z = static_cast<u32>(bz0); z < static_cast<u32>(bz1); z++) {
		for (u32 x = static_cast<u32>(bx0); x < static_cast<u32>(bx1); x++) {
			_bake_voxel(x, z, tri);
		}
	}
}

void Baker::_bake_voxel(u32 vx, u32 vz, const TriVoxelCache &tri) {
	if (!overlaps_voxel_fast(tri, vx, vz)) {
		return;
	}

	const i64 V = int_params_floor.voxel_size_units;
	const i64 x0 = static_cast<i64>(vx) * V;
	const i64 x1 = x0 + V;
	const i64 z0 = static_cast<i64>(vz) * V;
	const i64 z1 = z0 + V;

	bool has_hit = false;
	i32 y_min = INT32_MAX;
	i32 y_max = INT32_MIN;

	auto add_y = [&](i32 p_y) {
		if (!has_hit) {
			y_min = p_y;
			y_max = p_y;
			has_hit = true;
		} else {
			y_min = MIN(y_min, p_y);
			y_max = MAX(y_max, p_y);
		}
	};

	// 1. Triangle vertices inside the voxel column.
	for (u32 k = 0; k < 3; ++k) {
		const IPoint3 &v = tri.p[k];
		if (v.x >= x0 && v.x <= x1 && v.z >= z0 && v.z <= z1) {
			add_y(v.y);
		}
	}

	// 2. Intersections of triangle edges with the 4 voxel column walls.
	const i64 x_limits[2] = { x0, x1 };
	const i64 z_limits[2] = { z0, z1 };

	for (u32 k = 0; k < 3; ++k) {
		const IPoint3 &a = tri.p[k];
		const IPoint3 &b = tri.p[(k + 1) % 3];
		const i64 dx = static_cast<i64>(b.x) - a.x;
		const i64 dy = static_cast<i64>(b.y) - a.y;
		const i64 dz = static_cast<i64>(b.z) - a.z;

		if (dx != 0) {
			for (i64 limit : x_limits) {
				if ((a.x <= limit && b.x >= limit) || (b.x <= limit && a.x >= limit)) {
					i64 den = dx;
					i64 num = limit - a.x;
					if (den < 0) {
						den = -den;
						num = -num;
					}
					const i64 z_scaled = static_cast<i64>(a.z) * den + num * dz;
					if (z_scaled >= z0 * den && z_scaled <= z1 * den) {
						const i64 y_hit = static_cast<i64>(a.y) + Math::_round_div_i64(num * dy, den);
						add_y(static_cast<i32>(y_hit));
					}
				}
			}
		}

		if (dz != 0) {
			for (i64 limit : z_limits) {
				if ((a.z <= limit && b.z >= limit) || (b.z <= limit && a.z >= limit)) {
					i64 den = dz;
					i64 num = limit - a.z;
					if (den < 0) {
						den = -den;
						num = -num;
					}
					const i64 x_scaled = static_cast<i64>(a.x) * den + num * dx;
					if (x_scaled >= x0 * den && x_scaled <= x1 * den) {
						const i64 y_hit = static_cast<i64>(a.y) + Math::_round_div_i64(num * dy, den);
						add_y(static_cast<i32>(y_hit));
					}
				}
			}
		}
	}

	// 3. Voxel column corners inside the triangle (exact 2D barycentric Y evaluation).
	if (tri.area2_xz != 0) {
		const i64 sign = (tri.area2_xz > 0) ? 1 : -1;
		const u64 abs_area2 = Math::uabs64(tri.area2_xz);
		const IPoint3 &p0 = tri.p[0];
		const IPoint3 &p1 = tri.p[1];
		const IPoint3 &p2 = tri.p[2];
		const i64 dy1 = static_cast<i64>(p1.y) - p0.y;
		const i64 dy2 = static_cast<i64>(p2.y) - p0.y;

		const i64 cx[4] = { x0, x1, x1, x0 };
		const i64 cz[4] = { z0, z0, z1, z1 };

		for (u32 c = 0; c < 4; ++c) {
			const i64 qx = cx[c];
			const i64 qz = cz[c];
			const i64 w0 = ((static_cast<i64>(p1.x) - qx) * (static_cast<i64>(p2.z) - qz) -
								   (static_cast<i64>(p1.z) - qz) * (static_cast<i64>(p2.x) - qx)) *
					sign;
			if (w0 < 0) {
				continue;
			}
			const i64 w1 = ((static_cast<i64>(p2.x) - qx) * (static_cast<i64>(p0.z) - qz) -
								   (static_cast<i64>(p2.z) - qz) * (static_cast<i64>(p0.x) - qx)) *
					sign;
			if (w1 < 0) {
				continue;
			}
			const i64 w2 = ((static_cast<i64>(p0.x) - qx) * (static_cast<i64>(p1.z) - qz) -
								   (static_cast<i64>(p0.z) - qz) * (static_cast<i64>(p1.x) - qx)) *
					sign;
			if (w2 < 0) {
				continue;
			}

			const i64 y_hit = static_cast<i64>(p0.y) + _round_div_bary_s128(w1, dy1, w2, dy2, abs_area2);
			add_y(static_cast<i32>(y_hit));
		}
	}

	if (!has_hit) {
		return;
	}

	_insert_span(vx, vz, y_min, y_max, tri.is_walkable_top, tri.is_walkable_bottom);
}

void Baker::_consolidate_spans(u32 p_line_id, i32 merge_eps_units) {
	Line &l = voxels.get_line(p_line_id);

	const u32 count = l.spans.size();
	if (count <= 1) {
		if (count == 1) {
			l.spans[0].walkable_bottom = false;
		}
		return;
	}

	l.spans.sort();

	u32 write_idx = 0;
	for (u32 read_idx = 1; read_idx < count; ++read_idx) {
		LSpan &curr = l.spans[write_idx];
		const LSpan &next = l.spans[read_idx];

		if (static_cast<i64>(next.y_min) <= static_cast<i64>(curr.y_max) + merge_eps_units) {
			if (Math::uabs64(static_cast<i64>(next.y_max) - curr.y_max) <= static_cast<u64>(merge_eps_units)) {
				curr.walkable_top = curr.walkable_top || next.walkable_top;
			} else if (next.y_max > curr.y_max) {
				curr.walkable_top = next.walkable_top;
				curr.y_max = next.y_max;
			}

			if (Math::uabs64(static_cast<i64>(next.y_min) - curr.y_min) <= static_cast<u64>(merge_eps_units)) {
				curr.walkable_bottom = curr.walkable_bottom || next.walkable_bottom;
			}
		} else {
			++write_idx;
			l.spans[write_idx] = next;
		}
	}

	l.spans.resize(write_idx + 1);
	l.spans[0].walkable_bottom = false;
}

void Baker::_insert_span(u32 x, u32 y, i32 p_min_y, i32 p_max_y, bool p_walkable_top, bool p_walkable_bottom) {
	LSpan l;
	l.y_min = p_min_y;
	l.y_max = p_max_y;
	l.walkable_top = p_walkable_top;
	l.walkable_bottom = p_walkable_bottom;

	voxels.get_line_at_pos(IPoint2(x, y)).spans.push_back(l);
}

Baker::TriVoxelCache Baker::prepare_tri_cache(const IPoint3 p[3], u8 p_tri_flags) const {
	TriVoxelCache c;
	c.p[0] = p[0];
	c.p[1] = p[1];
	c.p[2] = p[2];

	const i64 e1x = static_cast<i64>(p[1].x) - p[0].x;
	const i64 e1y = static_cast<i64>(p[1].y) - p[0].y;
	const i64 e1z = static_cast<i64>(p[1].z) - p[0].z;
	const i64 e2x = static_cast<i64>(p[2].x) - p[0].x;
	const i64 e2y = static_cast<i64>(p[2].y) - p[0].y;
	const i64 e2z = static_cast<i64>(p[2].z) - p[0].z;

	c.area2_xz = e1x * e2z - e1z * e2x;

	const i64 norm_x = e1y * e2z - e1z * e2y;
	const i64 norm_y = e1z * e2x - e1x * e2z;
	const i64 norm_z = e1x * e2y - e1y * e2x;

	const u64 nx_abs = Math::uabs64(norm_x);
	const u64 ny_abs = Math::uabs64(norm_y);
	const u64 nz_abs = Math::uabs64(norm_z);
	const Math::U128 ny_sq = Math::U128::mul_u64(ny_abs, ny_abs);
	const Math::U128 norm_sq =
			Math::U128::mul_u64(nx_abs, nx_abs) +
			ny_sq +
			Math::U128::mul_u64(nz_abs, nz_abs);

	const i64 up_y = parameters.input_is_counter_clockwise ? norm_y : -norm_y;
	if (!norm_sq.is_zero()) {
		const bool double_sided = (p_tri_flags & TRI_DOUBLE_SIDED) != 0;
		const bool pass_floor_slope =
				Math::mul_cmp_u128(ny_sq, Math::U128::from_u64(Math::NP_Q30_ONE),
						norm_sq, Math::U128::from_u64(int_params_floor.cos_max_slope_sq_q30)) >= 0;
		const bool pass_ceiling_slope =
				Math::mul_cmp_u128(ny_sq, Math::U128::from_u64(Math::NP_Q30_ONE),
						norm_sq, Math::U128::from_u64(int_params_ceiling.cos_max_slope_sq_q30)) >= 0;

		c.is_walkable_top = (double_sided || up_y > 0) && pass_floor_slope;
		c.is_walkable_bottom = (double_sided || up_y < 0) && pass_ceiling_slope;
	}

	const i64 V = int_params_floor.voxel_size_units;
	for (i32 i = 0; i < 3; ++i) {
		const i32 next = (i + 1) % 3;
		const i64 nx = -(static_cast<i64>(p[next].z) - p[i].z);
		const i64 nz = (static_cast<i64>(p[next].x) - p[i].x);

		c.nx[i] = nx;
		c.nz[i] = nz;
		c.box_r_2[i] = V * (static_cast<i64>(Math::uabs64(nx)) + static_cast<i64>(Math::uabs64(nz)));

		const i64 d0 = 2 * (nx * p[0].x + nz * p[0].z);
		const i64 d1 = 2 * (nx * p[1].x + nz * p[1].z);
		const i64 d2 = 2 * (nx * p[2].x + nz * p[2].z);

		c.tri_min_2[i] = MIN(MIN(d0, d1), d2);
		c.tri_max_2[i] = MAX(MAX(d0, d1), d2);
	}
	return c;
}

bool Baker::overlaps_voxel_fast(const TriVoxelCache &c, u32 vx, u32 vz) const {
	const i64 V = int_params_floor.voxel_size_units;
	const i64 cx2 = (2 * static_cast<i64>(vx) + 1) * V;
	const i64 cz2 = (2 * static_cast<i64>(vz) + 1) * V;

	for (i32 i = 0; i < 3; ++i) {
		const i64 center_proj_2 = c.nx[i] * cx2 + c.nz[i] * cz2;
		if ((c.tri_min_2[i] - center_proj_2) > c.box_r_2[i] ||
				(c.tri_max_2[i] - center_proj_2) < -c.box_r_2[i]) {
			return false;
		}
	}
	return true;
}

void Baker::bake(const Parameters &p_parameters, Span<u32> p_indices, Span<FPoint3> p_verts, NavMeshData &r_out_floor_mesh, NavMeshData &r_out_ceiling_mesh, Span<u8> p_tri_flags) {
	if (!p_verts.size() || !p_indices.size()) {
		return;
	}

	NP_ERR_FAIL_COND((p_indices.size() % 3) != 0);
	const u32 num_tris = p_indices.size() / 3;

	// Are the material flags valid?
	Span<u8> tri_material_flags = Span<u8>();
	if (p_tri_flags.size()) {
		if (p_tri_flags.size() == num_tris) {
			tri_material_flags = p_tri_flags;
		} else {
			log("Baker::bake tri_material_flags are not supported for one of the mesh types, ignoring.");
		}
	}

	log(String("baking from ") + tri_material_flags.size() + " material flags.");

	parameters = p_parameters;
	parameters.quantize_bits = CLAMP(parameters.quantize_bits, 10u, 24u);
	parameters.max_climb = MIN(parameters.max_climb, (freal)0.02);

	const freal min_slope_climb = static_cast<freal>(1.5) * parameters.voxel_cell_size *
			Math::tan_real(Math::deg2rad(parameters.walkable_slope));
	const freal floor_link_climb = MAX(parameters.max_climb, min_slope_climb);
	const freal min_y_dev = MAX(parameters.voxel_cell_size, floor_link_climb * static_cast<freal>(0.6));
	parameters.max_y_deviation = MAX(MIN(parameters.max_y_deviation, MAX(parameters.max_climb * static_cast<freal>(0.6), static_cast<freal>(0.05))), min_y_dev);

	Parameters parameters_ceiling = parameters;
	parameters_ceiling.walkable_slope = 60.0;
	parameters_ceiling.max_climb = 1.5 * parameters.voxel_cell_size * Math::tan_real(Math::deg2rad(parameters_ceiling.walkable_slope));
	parameters_ceiling.max_y_deviation = 0.05;
	parameters_ceiling.agent_radius = 0;

	// 1. Compute world AABB from referenced vertices and derive uniform integer quantization.
	AABB raw_aabb;
	raw_aabb.position = p_verts[p_indices[0]];
	for (u32 n = 0; n < p_indices.size(); n++) {
		raw_aabb.expand_to(p_verts[p_indices[n]]);
	}

	log(String("Bake world RAW AABB is : ") + raw_aabb);

	const i32 half_range = (1 << (parameters.quantize_bits - 1)) - 1;
	const f64 max_extent = MAX(static_cast<f64>(raw_aabb.get_max_extent()), 1e-3);
	const f64 pad_world = 4.0 * static_cast<f64>(parameters.voxel_cell_size);
	const f64 q_scale = (2.0 * static_cast<f64>(half_range)) / (max_extent + pad_world);
	const f64 q_inv_scale = 1.0 / q_scale;

	const FPoint3 raw_center = raw_aabb.position + raw_aabb.size * static_cast<freal>(0.5);
	const f64 half_world = static_cast<f64>(half_range) * q_inv_scale;

	AABB world_aabb;
	world_aabb.position = FPoint3(
			static_cast<freal>(static_cast<f64>(raw_center.x) - half_world),
			static_cast<freal>(static_cast<f64>(raw_center.y) - half_world),
			static_cast<freal>(static_cast<f64>(raw_center.z) - half_world));
	world_aabb.size = FPoint3(
			static_cast<freal>(2.0 * half_world),
			static_cast<freal>(2.0 * half_world),
			static_cast<freal>(2.0 * half_world));

	auto to_units_pos = [&](freal p_val, i32 p_min_val) -> i32 {
		return MAX(p_min_val, static_cast<i32>(std::llround(static_cast<f64>(p_val) * q_scale)));
	};

	// 2. Convert all baker parameters to exact integer units.
	const i32 voxel_size_units = to_units_pos(parameters.voxel_cell_size, 1);

	int_params_floor = IntParameters{};
	int_params_floor.voxel_size_units = voxel_size_units;
	int_params_floor.agent_radius_units = (parameters.agent_radius > 0) ? to_units_pos(parameters.agent_radius, 0) : 0;
	int_params_floor.erode_radius_milli = (int_params_floor.agent_radius_units > 0)
			? static_cast<i32>(std::llround((static_cast<f64>(int_params_floor.agent_radius_units) / voxel_size_units) * ERODE_UNIT))
			: 0;
	int_params_floor.agent_height_units = to_units_pos(parameters.agent_height, 1);
	int_params_floor.max_climb_units = (parameters.max_climb > 0) ? to_units_pos(parameters.max_climb, 0) : 0;
	int_params_floor.link_climb_units = MAX(int_params_floor.max_climb_units, to_units_pos(floor_link_climb, 0));
	int_params_floor.max_jump_height_units = (parameters.max_jump_height > 0) ? to_units_pos(parameters.max_jump_height, 1) : 0;
	int_params_floor.max_drop_height_units = (parameters.max_drop_height > 0) ? to_units_pos(parameters.max_drop_height, 1) : 0;
	int_params_floor.max_y_deviation_units = to_units_pos(parameters.max_y_deviation, 1);
	int_params_floor.merge_eps_units = to_units_pos(static_cast<freal>(1e-4), 1);
	int_params_floor.wall_eps_units = MIN(to_units_pos(static_cast<freal>(0.02), 1), MAX(1, int_params_floor.agent_height_units / 4));
	int_params_floor.contour_max_error_units = MAX(1, static_cast<i32>(std::llround(static_cast<f64>(parameters.contour_max_error_voxels) * voxel_size_units)));
	int_params_floor.contour_max_edge_len_units = (parameters.contour_max_edge_length > 0) ? to_units_pos(parameters.contour_max_edge_length, voxel_size_units) : 0;
	int_params_floor.cos_max_slope_sq_q30 = Math::cos_deg_to_sq_q30(parameters.walkable_slope);
	int_params_floor.min_sin_sq_q30 = Math::sin_to_sq_q30(static_cast<freal>(1.5e-3));

	int_params_ceiling = int_params_floor;
	int_params_ceiling.agent_radius_units = 0;
	int_params_ceiling.erode_radius_milli = 0;
	int_params_ceiling.max_climb_units = to_units_pos(parameters_ceiling.max_climb, 1);
	int_params_ceiling.link_climb_units = int_params_ceiling.max_climb_units;
	int_params_ceiling.max_y_deviation_units = to_units_pos(parameters_ceiling.max_y_deviation, 1);
	int_params_ceiling.cos_max_slope_sq_q30 = Math::cos_deg_to_sq_q30(parameters_ceiling.walkable_slope);

	// 3. Quantize input vertices once into integer space centered at raw_center.
	Vector<IPoint3> q_verts;
	q_verts.resize(p_verts.size());
	for (u32 i = 0; i < p_verts.size(); ++i) {
		q_verts[i].quantize_from(p_verts[i], raw_center, q_scale);
	}

	IPoint3 q_min = q_verts[p_indices[0]];
	IPoint3 q_max = q_min;
	for (u32 n = 1; n < p_indices.size(); ++n) {
		const IPoint3 &v = q_verts[p_indices[n]];
		q_min.x = MIN(q_min.x, v.x);
		q_min.y = MIN(q_min.y, v.y);
		q_min.z = MIN(q_min.z, v.z);
		q_max.x = MAX(q_max.x, v.x);
		q_max.y = MAX(q_max.y, v.y);
		q_max.z = MAX(q_max.z, v.z);
	}

	// 4. Exact integer tile layout and binning.
	data.tile_width_units = 128 * voxel_size_units;
	data.tile_margin_units = 32 * voxel_size_units;
	data.tile_width_expanded_units = 192 * voxel_size_units;
	data.grid_origin_xz = IPoint2(q_min.x, q_min.z);

	data.tile_dims.x = static_cast<i32>(((static_cast<i64>(q_max.x) - q_min.x) / data.tile_width_units) + 1);
	data.tile_dims.y = static_cast<i32>(((static_cast<i64>(q_max.z) - q_min.z) / data.tile_width_units) + 1);

	log(String("Baker: tile dims ") + data.tile_dims + ", voxel_size_units=" + voxel_size_units);

	const u32 total_tiles = static_cast<u32>(data.tile_dims.x) * static_cast<u32>(data.tile_dims.y);
	data.tiles.clear();
	data.tiles.resize(total_tiles);

	for (i32 y = 0; y < data.tile_dims.y; y++) {
		for (i32 x = 0; x < data.tile_dims.x; x++) {
			Tile &tile = data.get_tile(IPoint2(x, y));
			tile.rect.position = IPoint2(
					data.grid_origin_xz.x + x * data.tile_width_units,
					data.grid_origin_xz.y + y * data.tile_width_units);
			tile.rect.size = IPoint2(data.tile_width_units, data.tile_width_units);

			tile.expanded_rect = tile.rect;
			tile.expanded_rect.grow(data.tile_margin_units);
		}
	}

	const u32 *inds = p_indices.ptr();
	for (u32 n = 0; n < num_tris; n++) {
		const IPoint3 &a = q_verts[*inds++];
		const IPoint3 &b = q_verts[*inds++];
		const IPoint3 &c = q_verts[*inds++];

		const i64 min_x = MIN(a.x, MIN(b.x, c.x)) - data.tile_margin_units - data.grid_origin_xz.x;
		const i64 max_x = MAX(a.x, MAX(b.x, c.x)) + data.tile_margin_units - data.grid_origin_xz.x;
		const i64 min_z = MIN(a.z, MIN(b.z, c.z)) - data.tile_margin_units - data.grid_origin_xz.y;
		const i64 max_z = MAX(a.z, MAX(b.z, c.z)) + data.tile_margin_units - data.grid_origin_xz.y;

		const i32 tx0 = CLAMP(static_cast<i32>(_floor_div(min_x, data.tile_width_units)), 0, data.tile_dims.x - 1);
		const i32 tx1 = CLAMP(static_cast<i32>(_floor_div(max_x, data.tile_width_units)) + 1, 0, data.tile_dims.x);
		const i32 tz0 = CLAMP(static_cast<i32>(_floor_div(min_z, data.tile_width_units)), 0, data.tile_dims.y - 1);
		const i32 tz1 = CLAMP(static_cast<i32>(_floor_div(max_z, data.tile_width_units)) + 1, 0, data.tile_dims.y);

		for (i32 ty = tz0; ty < tz1; ty++) {
			for (i32 tx = tx0; tx < tx1; tx++) {
				data.get_tile(IPoint2(tx, ty)).tris.push_back(n);
			}
		}
	}

	// 5. Initialize output meshes with world AABB and quantization metadata.
	auto init_mesh_meta = [&](NavMeshData &r_mesh) {
		r_mesh.clear();
		r_mesh.world_aabb = world_aabb;
		r_mesh.quantize_bits = parameters.quantize_bits;
		r_mesh.quantize_half_range = half_range;
		r_mesh.quantize_scale = q_scale;
		r_mesh.quantize_inv_scale = q_inv_scale;
	};
	init_mesh_meta(r_out_floor_mesh);
	init_mesh_meta(r_out_ceiling_mesh);

	std::unordered_map<WeldKey, u32, WeldKeyHash> weld_map_floor;
	std::unordered_map<WeldKey, u32, WeldKeyHash> weld_map_ceiling;

	// 6. Bake tiles.
	for (i32 y = 0; y < data.tile_dims.y; y++) {
		for (i32 x = 0; x < data.tile_dims.x; x++) {
			Tile &tile = data.get_tile(IPoint2(x, y));

			voxels.clear();
			_bake_tile(tile, p_indices, q_verts, tri_material_flags);

			for (u32 ceiling_run = 0; ceiling_run < 2; ceiling_run++) {
				const bool is_ceiling = (ceiling_run != 0);
				const IntParameters &curr_ip = is_ceiling ? int_params_ceiling : int_params_floor;

				_build_open_spans(curr_ip.agent_height_units, is_ceiling);
				_link_open_spans(curr_ip.agent_height_units, curr_ip.link_climb_units);
				_erode_walkable_area(curr_ip.erode_radius_milli, curr_ip.agent_height_units, curr_ip.wall_eps_units, is_ceiling);
				_build_regions_monotone();
				_merge_small_regions(16);

				_trace_region_contours(contours, !is_ceiling);
				for (u32 i = 0; i < contours.size(); ++i) {
					_simplify_contour(contours[i],
							curr_ip.contour_max_error_units,
							curr_ip.max_y_deviation_units,
							curr_ip.contour_max_edge_len_units);
				}

				_build_tile_polygons(
						is_ceiling ? r_out_ceiling_mesh : r_out_floor_mesh,
						is_ceiling ? weld_map_ceiling : weld_map_floor,
						tile.rect.position.x,
						tile.rect.position.y,
						parameters.max_verts_per_poly,
						curr_ip.max_y_deviation_units);
			}
		}
	}

	// 7. Integer post-processing (T-junction removal, strict convexity, vertex cap, sliver cleanup, jump-up edges).
	const i32 post_xz_eps = to_units_pos(static_cast<freal>(1e-3), 1);
	const u32 post_min_sin_sq_q30 = Math::sin_to_sq_q30(static_cast<freal>(1e-3));
	const i32 post_min_edge_len = to_units_pos(static_cast<freal>(1e-3), 1);
	const i32 post_min_altitude = to_units_pos(static_cast<freal>(1e-3), 1);
	const i32 post_fallback_y_dev = to_units_pos(static_cast<freal>(0.05), 1);
	const i32 post_min_collapse_len = to_units_pos(static_cast<freal>(0.01), 1);

	const u64 min_newell_len_units = static_cast<u64>(MAX(1LL, static_cast<i64>(std::llround(0.01 * q_scale * q_scale))));
	const Math::U128 post_min_normal_len_sq = Math::U128::mul_u64(min_newell_len_units, min_newell_len_units);

	for (u32 n = 0; n < 2; n++) {
		const bool is_ceiling = (n == 1);
		const Parameters &curr_parameters = is_ceiling ? parameters_ceiling : parameters;
		const IntParameters &curr_ip = is_ceiling ? int_params_ceiling : int_params_floor;

		const freal post_y_eps_f = MIN(
				curr_parameters.agent_height * static_cast<freal>(0.5),
				MAX(curr_parameters.max_y_deviation, curr_parameters.max_climb) + static_cast<freal>(0.05));
		const i32 post_y_eps = to_units_pos(post_y_eps_f, 1);

		NavMeshData &mesh = is_ceiling ? r_out_ceiling_mesh : r_out_floor_mesh;
		PostProcess pp;
		pp.process(
				mesh,
				curr_parameters.max_verts_per_poly,
				post_xz_eps,
				post_y_eps,
				post_min_sin_sq_q30,
				curr_ip.max_y_deviation_units,
				post_min_normal_len_sq,
				post_min_edge_len,
				post_min_altitude,
				post_fallback_y_dev,
				post_min_collapse_len);

		const bool has_jumps = (curr_ip.max_jump_height_units > 0) || (curr_parameters.max_drop_height >= 0);
		if (!is_ceiling && has_jumps) {
			//if (!is_ceiling && curr_ip.max_jump_height_units > 0) {
			const i32 ledge_erode_pad = curr_parameters.erode_ledges ? curr_ip.agent_radius_units : 0;
			const i32 max_xz_dist = curr_ip.agent_radius_units + ledge_erode_pad + ((5 * curr_ip.voxel_size_units + 1) / 2);
			const i32 min_jump_dy = MAX(post_fallback_y_dev, curr_ip.max_climb_units / 2);
			const i32 split_margin = MAX(2 * curr_ip.voxel_size_units, curr_ip.agent_radius_units / 2);

			pp.mark_jump_edges(
					mesh,
					curr_ip.max_jump_height_units,
					curr_ip.max_drop_height_units,
					min_jump_dy,
					max_xz_dist,
					split_margin,
					curr_ip.voxel_size_units,
					curr_parameters.max_verts_per_poly,
					post_min_sin_sq_q30,
					curr_ip.max_y_deviation_units,
					post_min_normal_len_sq,
					post_min_edge_len,
					post_min_altitude,
					post_fallback_y_dev,
					post_min_collapse_len);
#ifdef NP_DEV_ENABLED
			PostProcess::validate_mesh(mesh, "after_jump_up", true, post_min_edge_len, post_min_altitude, post_min_sin_sq_q30);
#endif
		}
	}

	// 8. Flip the ceiling so it points downward in the output.
	for (u32 i = 0; i < r_out_ceiling_mesh.vertices.size(); ++i) {
		r_out_ceiling_mesh.vertices[i].y = -r_out_ceiling_mesh.vertices[i].y;
	}
	for (u32 p = 0; p < r_out_ceiling_mesh.polys.size(); ++p) {
		const NavPoly &poly = r_out_ceiling_mesh.polys[p];
		if (poly.num_indices < 2) {
			continue;
		}
		u32 lo = poly.first_index;
		u32 hi = poly.first_index + poly.num_indices - 1;
		while (lo < hi) {
			NavPolyVert tmp = r_out_ceiling_mesh.poly_verts[lo];
			r_out_ceiling_mesh.poly_verts[lo] = r_out_ceiling_mesh.poly_verts[hi];
			r_out_ceiling_mesh.poly_verts[hi] = tmp;
			++lo;
			--hi;
		}
	}
}

} //namespace NavPhysics
