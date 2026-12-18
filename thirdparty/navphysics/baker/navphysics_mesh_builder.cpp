// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#include "navphysics_mesh_builder.h"

namespace NavPhysics {

static inline i64 _mb_floor_div(i64 p_a, i64 p_b) {
	return (p_a >= 0) ? (p_a / p_b) : ((p_a - p_b + 1) / p_b);
}

bool MeshBuilder::_sample_region_y(const Baker *p_baker, u16 p_region_id,
		i64 p_x, i64 p_z, i64 p_expected_y, i32 &r_y) const {
	if (p_baker == nullptr || p_region_id == 0 || p_baker->open_cells.is_empty()) {
		return false;
	}

	const i64 V = p_baker->int_params_floor.voxel_size_units;
	const i32 cx = CLAMP(static_cast<i32>(Baker::CORE_MIN) + static_cast<i32>(_mb_floor_div(p_x, V)),
			0, static_cast<i32>(Baker::WIDTH_VOXELS) - 1);
	const i32 cz = CLAMP(static_cast<i32>(Baker::CORE_MIN) + static_cast<i32>(_mb_floor_div(p_z, V)),
			0, static_cast<i32>(Baker::WIDTH_VOXELS) - 1);

	auto check_cell = [&](i32 vx, i32 vz, bool &r_found, u64 &r_best_dy, i32 &r_best_y) {
		if (vx < 0 || vx >= static_cast<i32>(Baker::WIDTH_VOXELS) ||
				vz < 0 || vz >= static_cast<i32>(Baker::WIDTH_VOXELS)) {
			return;
		}
		const Baker::OpenCell &cell = p_baker->open_cells[static_cast<u32>(vz) * Baker::WIDTH_VOXELS + static_cast<u32>(vx)];
		for (u32 i = 0; i < cell.count; ++i) {
			const Baker::OpenSpan &os = p_baker->open_spans[cell.index + i];
			if (os.region_id == p_region_id) {
				const u64 dy = Math::uabs64(static_cast<i64>(os.y) - p_expected_y);
				if (!r_found || dy < r_best_dy) {
					r_found = true;
					r_best_dy = dy;
					r_best_y = os.y;
				}
			}
		}
	};

	bool found = false;
	u64 best_dy = UINT64_MAX;
	i32 best_y = 0;
	check_cell(cx, cz, found, best_dy, best_y);

	// Fallback to immediate 4-neighbors if a simplified edge passes slightly outside a region boundary.
	if (!found) {
		constexpr int dx[4] = { -1, 1, 0, 0 };
		constexpr int dz[4] = { 0, 0, -1, 1 };
		for (int d = 0; d < 4; ++d) {
			check_cell(cx + dx[d], cz + dz[d], found, best_dy, best_y);
		}
	}

	if (found) {
		r_y = best_y;
	}
	return found;
}

u64 MeshBuilder::_segment_surface_y_error(const Baker *p_baker, u16 p_region_id,
		const IPoint3 &p_a, const IPoint3 &p_b) const {
	if (p_baker == nullptr || p_region_id == 0) {
		return 0;
	}

	const u64 len_sq = IPoint3::dist_sq_xz(p_a, p_b);
	if (len_sq == 0) {
		return 0;
	}

	const i64 V = MAX(1, p_baker->int_params_floor.voxel_size_units);
	const u64 len = Math::isqrt64(len_sq);
	const u32 num_samples = static_cast<u32>(CLAMP(len / static_cast<u64>(2 * V), static_cast<u64>(4), static_cast<u64>(16)));

	const i64 dx = static_cast<i64>(p_b.x) - p_a.x;
	const i64 dy = static_cast<i64>(p_b.y) - p_a.y;
	const i64 dz = static_cast<i64>(p_b.z) - p_a.z;
	const i64 den = static_cast<i64>(num_samples);

	u64 max_err = 0;
	for (u32 s = 1; s < num_samples; ++s) {
		const i64 si = static_cast<i64>(s);
		const i64 sx = static_cast<i64>(p_a.x) + Math::_round_div_i64(si * dx, den);
		const i64 sy = static_cast<i64>(p_a.y) + Math::_round_div_i64(si * dy, den);
		const i64 sz = static_cast<i64>(p_a.z) + Math::_round_div_i64(si * dz, den);

		i32 span_y = 0;
		if (_sample_region_y(p_baker, p_region_id, sx, sz, sy, span_y)) {
			const u64 err = Math::uabs64(sy - span_y);
			if (err > max_err) {
				max_err = err;
			}
		}
	}
	return max_err;
}

u64 MeshBuilder::_ear_surface_y_error(const Baker *p_baker, u16 p_region_id,
		const IPoint3 &p_a, const IPoint3 &p_b, const IPoint3 &p_c) const {
	u64 max_err = _segment_surface_y_error(p_baker, p_region_id, p_a, p_c);

	// Also check the triangle centroid so triangles spanning a ridge on two slope edges are caught.
	const i64 cx = (static_cast<i64>(p_a.x) + p_b.x + p_c.x) / 3;
	const i64 cy = (static_cast<i64>(p_a.y) + p_b.y + p_c.y) / 3;
	const i64 cz = (static_cast<i64>(p_a.z) + p_b.z + p_c.z) / 3;
	i32 span_y = 0;
	if (_sample_region_y(p_baker, p_region_id, cx, cz, cy, span_y)) {
		const u64 err = Math::uabs64(cy - span_y);
		if (err > max_err) {
			max_err = err;
		}
	}
	return max_err;
}

void MeshBuilder::_point_segment_error_xz_y(const Baker::ContourVert &p, const Baker::ContourVert &a, const Baker::ContourVert &b,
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

void MeshBuilder::simplify_contour(Baker::RegionContour &contour, i32 tile_w,
		i32 max_error_units, i32 max_y_deviation_units, i32 max_edge_len_units,
		const Baker::DebugProbe *p_dbg) const {
	const u32 n = contour.verts.size();
	if (n <= 3) {
		return;
	}

	const bool dbg_active = (p_dbg != nullptr && p_dbg->in_tile);

	Vector<bool> keep;
	Vector<u8> keep_reason;
	keep.resize(n);
	if (dbg_active) {
		keep_reason.resize(n);
	}
	for (u32 i = 0; i < n; ++i) {
		keep[i] = false;
		if (dbg_active) {
			keep_reason[i] = 0;
		}
	}

	auto mark_keep = [&](u32 p_idx, u8 p_reason) {
		keep[p_idx] = true;
		if (dbg_active) {
			keep_reason[p_idx] = p_reason;
		}
	};

	// 1. Always keep mandatory anchor vertices:
	//    - Where neighbor_reg or edge_flags changes (portal / wall-to-ledge start/end)
	//    - Non-collinear vertices sitting on the tile boundary (ensures seamless tile stitching)
	u32 anchor_count = 0;
	for (u32 i = 0; i < n; ++i) {
		const u32 prev = (i + n - 1) % n;
		const Baker::ContourVert &v = contour.verts[i];
		const Baker::ContourVert &v_prev = contour.verts[prev];
		const Baker::ContourVert &v_next = contour.verts[(i + 1) % n];

		const bool reg_change = (v.neighbor_reg != v_next.neighbor_reg);
		const bool flag_change = (v.edge_flags != v_next.edge_flags);

		const bool on_x0 = (v.x <= 0) && (v_prev.x <= 0) && (v_next.x <= 0);
		const bool on_x1 = (v.x >= tile_w) && (v_prev.x >= tile_w) && (v_next.x >= tile_w);
		const bool on_z0 = (v.z <= 0) && (v_prev.z <= 0) && (v_next.z <= 0);
		const bool on_z1 = (v.z >= tile_w) && (v_prev.z >= tile_w) && (v_next.z >= tile_w);
		const bool collinear_tile_edge = on_x0 || on_x1 || on_z0 || on_z1;
		const bool on_tile_edge = (v.x <= 0 || v.x >= tile_w || v.z <= 0 || v.z >= tile_w) && !collinear_tile_edge;

		if (reg_change || flag_change || on_tile_edge) {
			mark_keep(i, reg_change ? 1 : (flag_change ? 2 : 3));
			anchor_count++;
		}
	}

	if (anchor_count < 2) {
		u32 min_x_min_z = 0, min_x_max_z = 0;
		u32 max_x_min_z = 0, max_x_max_z = 0;
		for (u32 i = 1; i < n; ++i) {
			const Baker::ContourVert &c = contour.verts[i];
			if (c.x < contour.verts[min_x_min_z].x || (c.x == contour.verts[min_x_min_z].x && c.z < contour.verts[min_x_min_z].z)) {
				min_x_min_z = i;
			}
			if (c.x < contour.verts[min_x_max_z].x || (c.x == contour.verts[min_x_max_z].x && c.z > contour.verts[min_x_max_z].z)) {
				min_x_max_z = i;
			}
			if (c.x > contour.verts[max_x_min_z].x || (c.x == contour.verts[max_x_min_z].x && c.z < contour.verts[max_x_min_z].z)) {
				max_x_min_z = i;
			}
			if (c.x > contour.verts[max_x_max_z].x || (c.x == contour.verts[max_x_max_z].x && c.z > contour.verts[max_x_max_z].z)) {
				max_x_max_z = i;
			}
		}
		mark_keep(min_x_min_z, 4);
		mark_keep(min_x_max_z, 4);
		mark_keep(max_x_min_z, 4);
		mark_keep(max_x_max_z, 4);
	}
#if 0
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
		mark_keep(min_i, 4);
		mark_keep(max_i, 4);
	}
#endif

	// 2. Iterative RDP subdivision between consecutive kept anchors.
	auto less_cv = [](const Baker::ContourVert &a, const Baker::ContourVert &b) -> bool {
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
			const Baker::ContourVert &seg_a = flip ? contour.verts[next] : contour.verts[curr];
			const Baker::ContourVert &seg_b = flip ? contour.verts[curr] : contour.verts[next];

			bool any_exceeds = false;
			u64 best_num = 0;
			u64 best_den = 1;
			u32 worst_idx = UINT32_MAX;
			bool worst_is_y = false;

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
					worst_is_y = use_y;
				}
			}

			if (any_exceeds && worst_idx != UINT32_MAX) {
				mark_keep(worst_idx, worst_is_y ? 6 : 5);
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
					const Baker::ContourVert &a = contour.verts[curr];
					const Baker::ContourVert &b = contour.verts[next];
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
								mark_keep(best_idx, 7);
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
	Vector<Baker::ContourVert> simplified;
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
			mark_keep(best_idx, 8);
			simplified.clear();
			for (u32 i = 0; i < n; ++i) {
				if (keep[i]) {
					simplified.push_back(contour.verts[i]);
				}
			}
		}
	}

	if (dbg_active) {
		bool near = false;
		for (u32 i = 0; i < n; ++i) {
			if (p_dbg->is_near_local(contour.verts[i].x, contour.verts[i].z)) {
				near = true;
				break;
			}
		}
		if (near) {
			static const char *REASON_NAMES[9] = {
				"none", "portal_reg", "portal_flag", "tile_edge",
				"minmax_fb", "rdp_xz", "rdp_y", "max_edge_len", "min3_fb"
			};
			log(String("[DBG:simplify] reg=") + contour.region_id + " raw_verts=" + n + " kept=" + simplified.size());
			for (u32 i = 0; i < n; ++i) {
				if (!keep[i]) {
					continue;
				}
				const Baker::ContourVert &cv = contour.verts[i];
				log(String("  keep orig[") + i + "]=(" + (p_dbg->tile_origin_x + cv.x) + "," + cv.y + "," + (p_dbg->tile_origin_z + cv.z) +
						") nreg=" + cv.neighbor_reg + " flags=" + cv.edge_flags +
						" reason=" + REASON_NAMES[keep_reason[i]]);
			}
		}
	}

	if (simplified.size() >= 3) {
		contour.verts = simplified;
	}
}

bool MeshBuilder::_tri_quality_xz(const IPoint3 &a, const IPoint3 &b, const IPoint3 &c, i64 sign,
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

bool MeshBuilder::_point_in_tri_xz(const IPoint3 &p, const IPoint3 &a, const IPoint3 &b, const IPoint3 &c, i64 sign) const {
	if (IPoint3::dist_sq_xz(a, b) == 0 || IPoint3::dist_sq_xz(b, c) == 0 || IPoint3::dist_sq_xz(c, a) == 0) {
		return false;
	}
	const i64 d1 = IPoint3::cross_xz(a, b, p) * sign;
	const i64 d2 = IPoint3::cross_xz(b, c, p) * sign;
	const i64 d3 = IPoint3::cross_xz(c, a, p) * sign;
	return (d1 >= 0) && (d2 >= 0) && (d3 >= 0);
}

void MeshBuilder::_triangulate_contour(const Baker *p_baker, u16 p_region_id,
		const Vector<IPoint3> &verts, i32 max_y_deviation_units,
		i32 link_climb_units, Vector<Tri> &out_tris) const {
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

	// Allow contour corner_y MAX offset + normal simplification y tolerance before penalizing.
	const u64 y_tol = static_cast<u64>(MAX(1, max_y_deviation_units)) + static_cast<u64>(MAX(0, link_climb_units));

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
		bool best_tier0 = false;
		u64 best_y_err = UINT64_MAX;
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
			const u64 ear_y_err = _ear_surface_y_error(p_baker, p_region_id, a, b, c);
			const bool tier0 = (ear_y_err <= y_tol);

			if (has_best) {
				if (best_tier0 && !tier0) {
					continue;
				}
				if (tier0 == best_tier0) {
					if (!tier0) {
						if (ear_y_err > best_y_err) {
							continue;
						}
						if (ear_y_err == best_y_err && diag_len_sq > best_diag_len_sq) {
							continue;
						}
						if (ear_y_err == best_y_err && diag_len_sq == best_diag_len_sq &&
								Math::compare_sin_turn(tri_a2, tri_w1, tri_w2, best_area2, best_w1, best_w2) <= 0) {
							continue;
						}
					} else {
						if (diag_len_sq > best_diag_len_sq) {
							continue;
						}
						if (diag_len_sq == best_diag_len_sq &&
								Math::compare_sin_turn(tri_a2, tri_w1, tri_w2, best_area2, best_w1, best_w2) <= 0) {
							continue;
						}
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
				best_tier0 = tier0;
				best_y_err = ear_y_err;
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
			best_tier0 = false;
			best_y_err = UINT64_MAX;
			best_diag_len_sq = UINT64_MAX;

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
				const u64 ear_y_err = _ear_surface_y_error(p_baker, p_region_id, a, b, c);
				const bool tier0 = (ear_y_err <= y_tol);

				if (fallback_idx != UINT32_MAX) {
					if (best_tier0 && !tier0) {
						continue;
					}
					if (tier0 == best_tier0) {
						if (!tier0) {
							if (ear_y_err > best_y_err) {
								continue;
							}
							if (ear_y_err == best_y_err && diag_len_sq > best_diag_len_sq) {
								continue;
							}
							if (ear_y_err == best_y_err && diag_len_sq == best_diag_len_sq &&
									Math::compare_sin_turn(tri_a2, tri_w1, tri_w2, best_area2, best_w1, best_w2) <= 0) {
								continue;
							}
						} else {
							if (diag_len_sq > best_diag_len_sq) {
								continue;
							}
							if (diag_len_sq == best_diag_len_sq &&
									Math::compare_sin_turn(tri_a2, tri_w1, tri_w2, best_area2, best_w1, best_w2) <= 0) {
								continue;
							}
						}
					}
				}

				best_tier0 = tier0;
				best_y_err = ear_y_err;
				best_area2 = tri_a2;
				best_w1 = tri_w1;
				best_w2 = tri_w2;
				best_diag_len_sq = diag_len_sq;
				fallback_idx = i;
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

void MeshBuilder::_flip_edges_delaunay(const Baker *p_baker, u16 p_region_id,
		const Vector<IPoint3> &verts, Vector<Tri> &tris,
		i32 max_y_deviation_units, i32 link_climb_units) const {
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
	const u64 y_tol = static_cast<u64>(MAX(1, max_y_deviation_units)) + static_cast<u64>(MAX(0, link_climb_units));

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

				const u32 quad[4] = { a, u, d, v };
				const bool is_coplanar = PolyGeom::is_poly_coplanar_y(verts.ptr(), quad, 4, static_cast<u64>(MAX(0, max_y_deviation_units)));

				if (!is_coplanar) {
					// Only flip across a non-coplanar quad if the old diagonal/tris deviate from the surface
					// and the flipped diagonal/tris follow it cleanly (asymmetric check prevents ping-pong).
					const u64 old_err = MAX(
							_ear_surface_y_error(p_baker, p_region_id, verts[u], verts[a], verts[v]),
							_ear_surface_y_error(p_baker, p_region_id, verts[v], verts[d], verts[u]));
					if (old_err <= y_tol) {
						continue;
					}

					const u64 new_err = MAX(
							_ear_surface_y_error(p_baker, p_region_id, verts[a], verts[u], verts[d]),
							_ear_surface_y_error(p_baker, p_region_id, verts[d], verts[v], verts[a]));
					if (new_err > y_tol) {
						continue;
					}
				} else {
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

bool MeshBuilder::_is_poly_convex_xz(const Vector<u32> &poly, const Vector<IPoint3> &verts, u32 min_sin_sq_q30) const {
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
		if (!Math::sin_turn_greater_than(cross, lab_sq, lbc_sq, false, min_sin_sq_q30)) {
			return false;
		}
	}
	return true;
}

bool MeshBuilder::_is_poly_coplanar(const Vector<u32> &poly, const Vector<IPoint3> &verts, i32 max_y_deviation_units) const {
	return PolyGeom::is_poly_coplanar_y(verts.ptr(), poly.ptr(), poly.size(), static_cast<u64>(MAX(0, max_y_deviation_units)));
}

void MeshBuilder::_merge_tris_to_convex_polys(const Vector<IPoint3> &verts, const Vector<Tri> &tris,
		u32 max_verts_per_poly, i32 max_y_deviation_units, u32 min_sin_sq_q30,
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

								if (_is_poly_convex_xz(merged, verts, min_sin_sq_q30) &&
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

u32 MeshBuilder::_get_or_add_welded_vertex(Baker::NavMeshData &mesh, WeldMap &weld_map,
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

void MeshBuilder::build_tile_polygons(const Baker *p_baker,
		const Vector<Baker::RegionContour> &p_contours,
		Baker::NavMeshData &out_mesh,
		WeldMap &weld_map,
		i32 tile_core_origin_x, i32 tile_core_origin_z,
		u32 max_verts_per_poly, i32 max_y_deviation_units,
		i32 link_climb_units, u32 min_sin_sq_q30) const {
	Vector<IPoint3> c_pts;
	Vector<Tri> tris;
	Vector<Vector<u32>> local_polys;

	for (u32 c = 0; c < p_contours.size(); ++c) {
		const Vector<Baker::ContourVert> &cverts = p_contours[c].verts;
		if (cverts.size() < 3) {
			continue;
		}

		c_pts.resize(cverts.size());
		for (u32 k = 0; k < cverts.size(); ++k) {
			c_pts[k] = IPoint3(cverts[k].x, cverts[k].y, cverts[k].z);
		}

		const u16 region_id = p_contours[c].region_id;
		_triangulate_contour(p_baker, region_id, c_pts, max_y_deviation_units, link_climb_units, tris);
		_flip_edges_delaunay(p_baker, region_id, c_pts, tris, max_y_deviation_units, link_climb_units);
		_merge_tris_to_convex_polys(c_pts, tris, max_verts_per_poly, max_y_deviation_units, min_sin_sq_q30, local_polys);

		bool dbg_near = false;
		if (p_baker && p_baker->dbg.in_tile) {
			for (u32 k = 0; k < cverts.size(); ++k) {
				if (p_baker->dbg.is_near_local(cverts[k].x, cverts[k].z)) {
					dbg_near = true;
					break;
				}
			}
			if (dbg_near) {
				log(String("[DBG:build_polys] reg=") + region_id +
						" contour_verts=" + cverts.size() +
						" tris=" + tris.size() +
						" merged_polys=" + local_polys.size());
			}
		}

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

				const Baker::ContourVert &cv = cverts[c_curr];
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
				Baker::NavPoly nav_poly;
				nav_poly.first_index = first_index;
				nav_poly.num_indices = num_indices;
				const u32 emitted_idx = out_mesh.polys.size();
				out_mesh.polys.push_back(nav_poly);

				if (dbg_near) {
					log(String("  emitted poly ") + emitted_idx + " (reg=" + region_id + ", verts=" + num_indices + ")");
				}
			} else {
				out_mesh.poly_verts.resize(first_index);
			}
		}
	}
}

} // namespace NavPhysics
