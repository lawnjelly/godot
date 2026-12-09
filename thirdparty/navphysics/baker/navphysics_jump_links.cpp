// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#include "navphysics_jump_links.h"

namespace NavPhysics {

static inline i64 _jump_floor_div(i64 p_a, i64 p_b) {
	return (p_a >= 0) ? (p_a / p_b) : ((p_a - p_b + 1) / p_b);
}

static inline i64 _jump_round_div_s128_i64(i64 p_a, i64 p_b, u64 p_den) {
	if (p_a == 0 || p_b == 0) {
		return 0;
	}
	const bool neg = (p_a < 0) != (p_b < 0);
	const Math::U128 prod = Math::U128::mul_u64(Math::uabs64(p_a), Math::uabs64(p_b));
	const Math::U128 rounded = prod + Math::U128::from_u64(p_den >> 1);
	const u64 q = Math::_div_u128_u64(rounded, p_den);
	return neg ? -static_cast<i64>(q) : static_cast<i64>(q);
}

bool JumpLinks::_is_column_blocked(const Baker &p_baker, i32 p_vx, i32 p_vz, i64 p_body_min, i64 p_body_max) {
	if (p_vx < 0 || p_vz < 0 ||
			static_cast<u32>(p_vx) >= p_baker.solid_grid.width ||
			static_cast<u32>(p_vz) >= p_baker.solid_grid.height) {
		return false;
	}

	const Baker::OpenCell &sc = p_baker.solid_grid.cells[static_cast<u32>(p_vz) * p_baker.solid_grid.width + static_cast<u32>(p_vx)];
	for (u32 i = 0; i < sc.count; ++i) {
		const Baker::SolidSpan &sp = p_baker.solid_grid.spans[sc.index + i];
		if (static_cast<i64>(sp.y_max) > p_body_min && static_cast<i64>(sp.y_min) < p_body_max) {
			return true;
		}
	}
	return false;
}

bool JumpLinks::_is_start_overhang_blocked(const Baker &p_baker, i32 p_vx, i32 p_vz, i64 p_floor_y, i64 p_floor_tol, i64 p_head_y) {
	if (p_vx < 0 || p_vz < 0 ||
			static_cast<u32>(p_vx) >= p_baker.solid_grid.width ||
			static_cast<u32>(p_vz) >= p_baker.solid_grid.height) {
		return false;
	}

	const i64 min_overhang_y = p_floor_y + p_floor_tol;
	const Baker::OpenCell &sc = p_baker.solid_grid.cells[static_cast<u32>(p_vz) * p_baker.solid_grid.width + static_cast<u32>(p_vx)];
	for (u32 i = 0; i < sc.count; ++i) {
		const Baker::SolidSpan &sp = p_baker.solid_grid.spans[sc.index + i];
		if (static_cast<i64>(sp.y_min) > min_overhang_y && static_cast<i64>(sp.y_min) < p_head_y) {
			return true;
		}
	}
	return false;
}

bool JumpLinks::is_corridor_clear(const Baker &p_baker, const IPoint3 &p_from, const IPoint3 &p_to) {
	if (p_baker.solid_grid.width == 0 || p_baker.solid_grid.height == 0) {
		return true;
	}

	const i64 V = p_baker.int_params_floor.voxel_size_units;
	const i64 ox = p_baker.data.grid_origin_xz.x;
	const i64 oz = p_baker.data.grid_origin_xz.y;

	const i64 floor_tol = static_cast<i64>(p_baker.int_params_floor.wall_eps_units) + p_baker.int_params_floor.max_y_deviation_units;
	const i64 y_hi = MAX(static_cast<i64>(p_from.y), static_cast<i64>(p_to.y));
	const i64 body_min = y_hi + floor_tol;
	const i64 body_max = y_hi + p_baker.int_params_floor.agent_height_units;

	const i32 from_vx = static_cast<i32>(_jump_floor_div(static_cast<i64>(p_from.x) - ox, V));
	const i32 from_vz = static_cast<i32>(_jump_floor_div(static_cast<i64>(p_from.z) - oz, V));
	const i32 to_vx = static_cast<i32>(_jump_floor_div(static_cast<i64>(p_to.x) - ox, V));
	const i32 to_vz = static_cast<i32>(_jump_floor_div(static_cast<i64>(p_to.z) - oz, V));

	// Check endpoint columns for walls/ceilings taller than y_hi, plus overhangs above a lower endpoint.
	if (_is_column_blocked(p_baker, from_vx, from_vz, body_min, body_max) ||
			_is_column_blocked(p_baker, to_vx, to_vz, body_min, body_max)) {
		return false;
	}
	if (p_to.y > p_from.y && _is_start_overhang_blocked(p_baker, from_vx, from_vz, p_from.y, floor_tol, body_max)) {
		return false;
	}
	if (p_from.y > p_to.y && _is_start_overhang_blocked(p_baker, to_vx, to_vz, p_to.y, floor_tol, body_max)) {
		return false;
	}

	const i64 dx = static_cast<i64>(p_to.x) - p_from.x;
	const i64 dz = static_cast<i64>(p_to.z) - p_from.z;
	const u64 len_sq = static_cast<u64>(dx * dx) + static_cast<u64>(dz * dz);
	if (len_sq == 0) {
		return true;
	}

	// Ensure at least 3/4 voxel half-width so diagonal rays cannot leak between 4-connected corners,
	// while subtracting half a voxel from agent_radius avoids false hits on walls already eroded from.
	const i64 min_ray_r = MAX(static_cast<i64>(1), (V * 3) / 4);
	const i64 r_check = MAX(min_ray_r, static_cast<i64>(p_baker.int_params_floor.agent_radius_units) - (V >> 1));
	const u64 r_check_sq = static_cast<u64>(r_check) * static_cast<u64>(r_check);
	const Math::U128 r_sq_len_sq = Math::U128::mul_u64(r_check_sq, len_sq);

	const i32 vx_min = CLAMP(static_cast<i32>(_jump_floor_div(MIN(static_cast<i64>(p_from.x), static_cast<i64>(p_to.x)) - r_check - ox, V)),
			0, static_cast<i32>(p_baker.solid_grid.width) - 1);
	const i32 vx_max = CLAMP(static_cast<i32>(_jump_floor_div(MAX(static_cast<i64>(p_from.x), static_cast<i64>(p_to.x)) + r_check - ox, V)),
			0, static_cast<i32>(p_baker.solid_grid.width) - 1);
	const i32 vz_min = CLAMP(static_cast<i32>(_jump_floor_div(MIN(static_cast<i64>(p_from.z), static_cast<i64>(p_to.z)) - r_check - oz, V)),
			0, static_cast<i32>(p_baker.solid_grid.height) - 1);
	const i32 vz_max = CLAMP(static_cast<i32>(_jump_floor_div(MAX(static_cast<i64>(p_from.z), static_cast<i64>(p_to.z)) + r_check - oz, V)),
			0, static_cast<i32>(p_baker.solid_grid.height) - 1);

	const i64 half_v = V >> 1;

	for (i32 vz = vz_min; vz <= vz_max; ++vz) {
		const i64 cz = oz + static_cast<i64>(vz) * V + half_v;
		const i64 apz = cz - p_from.z;

		for (i32 vx = vx_min; vx <= vx_max; ++vx) {
			const i64 cx = ox + static_cast<i64>(vx) * V + half_v;
			const i64 apx = cx - p_from.x;

			// Restrict to columns strictly between p_from and p_to so walls behind either platform don't block.
			const i64 dot = apx * dx + apz * dz;
			if (dot <= 0 || static_cast<u64>(dot) >= len_sq) {
				continue;
			}

			const i64 cross = apx * dz - apz * dx;
			const u64 abs_c = Math::uabs64(cross);
			if (Math::U128::mul_u64(abs_c, abs_c) > r_sq_len_sq) {
				continue;
			}

			if (_is_column_blocked(p_baker, vx, vz, body_min, body_max)) {
				return false;
			}
		}
	}

	return true;
}

void JumpLinks::resolve_jump_links(const Baker &p_baker, const Baker::IntParameters &p_ip,
		i32 p_min_jump_dy, Baker::NavMeshData &r_mesh) {
	r_mesh.jump_links.clear();

	if (p_ip.max_jump_distance_units <= 0 || r_mesh.polys.is_empty() || r_mesh.vertices.is_empty()) {
		return;
	}

	auto make_edge_key = [](u32 p_a, u32 p_b) -> u64 {
		return (static_cast<u64>(p_a) << 32) | static_cast<u64>(p_b);
	};

	std::unordered_map<u64, u8> directed_edges;
	directed_edges.reserve(r_mesh.poly_verts.size());
	for (u32 p = 0; p < r_mesh.polys.size(); ++p) {
		const Baker::NavPoly &poly = r_mesh.polys[p];
		for (u32 k = 0; k < poly.num_indices; ++k) {
			const u32 u = r_mesh.poly_verts[poly.first_index + k].vert;
			const u32 v = r_mesh.poly_verts[poly.first_index + ((k + 1) % poly.num_indices)].vert;
			directed_edges[make_edge_key(u, v)] = 1;
		}
	}

	struct JumpEdge {
		u32 poly_vert_idx = 0;
		u32 poly_idx = 0;
		IPoint3 a;
		IPoint3 b;
		i64 dx = 0, dz = 0;
		i64 nx = 0, nz = 0;
		u64 len_sq = 0;
		u64 len = 0;
		u8 edge_flags = 0;
	};

	constexpr u8 SOURCE_JUMP_FLAG = Baker::EDGE_JUMP_DOWN | Baker::EDGE_JUMP_UP | Baker::EDGE_JUMP_CROSS;
	Vector<JumpEdge> edges;
	bool has_source_edge = false;

	i32 min_x = INT32_MAX, max_x = INT32_MIN;
	i32 min_z = INT32_MAX, max_z = INT32_MIN;

	for (u32 p = 0; p < r_mesh.polys.size(); ++p) {
		const Baker::NavPoly &poly = r_mesh.polys[p];
		for (u32 k = 0; k < poly.num_indices; ++k) {
			const u32 pv_idx = poly.first_index + k;
			const Baker::NavPolyVert &pv = r_mesh.poly_verts[pv_idx];
			const u32 u = pv.vert;
			const u32 v = r_mesh.poly_verts[poly.first_index + ((k + 1) % poly.num_indices)].vert;
			if (directed_edges.count(make_edge_key(v, u)) != 0) {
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

			if ((pv.edge_flags & SOURCE_JUMP_FLAG) != 0) {
				has_source_edge = true;
			}

			JumpEdge je;
			je.poly_vert_idx = pv_idx;
			je.poly_idx = p;
			je.a = A;
			je.b = B;
			je.dx = dx;
			je.dz = dz;
			je.nx = dz;
			je.nz = -dx;
			je.len_sq = len_sq;
			je.len = Math::isqrt64(len_sq);
			je.edge_flags = pv.edge_flags;
			edges.push_back(je);

			min_x = MIN(min_x, MIN(A.x, B.x));
			max_x = MAX(max_x, MAX(A.x, B.x));
			min_z = MIN(min_z, MIN(A.z, B.z));
			max_z = MAX(max_z, MAX(A.z, B.z));
		}
	}

	if (!has_source_edge || edges.size() < 2) {
		return;
	}

#if 0
	constexpr u8 ANY_JUMP_FLAG = Baker::EDGE_JUMP_DOWN | Baker::EDGE_JUMP_UP | Baker::EDGE_JUMP_ACCEPT | Baker::EDGE_JUMP_CROSS;
	Vector<JumpEdge> edges;

	i32 min_x = INT32_MAX, max_x = INT32_MIN;
	i32 min_z = INT32_MAX, max_z = INT32_MIN;

	for (u32 p = 0; p < r_mesh.polys.size(); ++p) {
		const Baker::NavPoly &poly = r_mesh.polys[p];
		for (u32 k = 0; k < poly.num_indices; ++k) {
			const u32 pv_idx = poly.first_index + k;
			const Baker::NavPolyVert &pv = r_mesh.poly_verts[pv_idx];
			if ((pv.edge_flags & ANY_JUMP_FLAG) == 0) {
				continue;
			}
			const u32 u = pv.vert;
			const u32 v = r_mesh.poly_verts[poly.first_index + ((k + 1) % poly.num_indices)].vert;
			if (directed_edges.count(make_edge_key(v, u)) != 0) {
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

			JumpEdge je;
			je.poly_vert_idx = pv_idx;
			je.poly_idx = p;
			je.a = A;
			je.b = B;
			je.dx = dx;
			je.dz = dz;
			je.nx = dz;
			je.nz = -dx;
			je.len_sq = len_sq;
			je.len = Math::isqrt64(len_sq);
			je.edge_flags = pv.edge_flags;
			edges.push_back(je);

			min_x = MIN(min_x, MIN(A.x, B.x));
			max_x = MAX(max_x, MAX(A.x, B.x));
			min_z = MIN(min_z, MIN(A.z, B.z));
			max_z = MAX(max_z, MAX(A.z, B.z));
		}
	}

	if (edges.size() < 2) {
		return;
	}
#endif

	constexpr i32 GRID_DIM = 64;
	const i64 span_x = MAX(static_cast<i64>(1), static_cast<i64>(max_x) - min_x + 1);
	const i64 span_z = MAX(static_cast<i64>(1), static_cast<i64>(max_z) - min_z + 1);
	const i64 cell_x = MAX(static_cast<i64>(1), (span_x + GRID_DIM - 1) / GRID_DIM);
	const i64 cell_z = MAX(static_cast<i64>(1), (span_z + GRID_DIM - 1) / GRID_DIM);

	auto to_cell_x = [&](i64 x) -> i32 {
		return CLAMP(static_cast<i32>((x - min_x) / cell_x), 0, GRID_DIM - 1);
	};
	auto to_cell_z = [&](i64 z) -> i32 {
		return CLAMP(static_cast<i32>((z - min_z) / cell_z), 0, GRID_DIM - 1);
	};

	Vector<Vector<u32>> grid;
	grid.resize(GRID_DIM * GRID_DIM);
	for (u32 i = 0; i < edges.size(); ++i) {
		const JumpEdge &e = edges[i];
		const i32 gx0 = to_cell_x(MIN(e.a.x, e.b.x));
		const i32 gx1 = to_cell_x(MAX(e.a.x, e.b.x));
		const i32 gz0 = to_cell_z(MIN(e.a.z, e.b.z));
		const i32 gz1 = to_cell_z(MAX(e.a.z, e.b.z));
		for (i32 gz = gz0; gz <= gz1; ++gz) {
			for (i32 gx = gx0; gx <= gx1; ++gx) {
				grid[gz * GRID_DIM + gx].push_back(i);
			}
		}
	}

	struct SortableJumpLink {
		Baker::JumpLink link;
		bool operator<(const SortableJumpLink &o) const {
			if (link.from_poly_vert_idx != o.link.from_poly_vert_idx) {
				return link.from_poly_vert_idx < o.link.from_poly_vert_idx;
			}
			return link.to_poly_vert_idx < o.link.to_poly_vert_idx;
		}
	};

	const i64 max_dist = p_ip.max_jump_distance_units;
	const u64 max_dist_sq = static_cast<u64>(max_dist) * static_cast<u64>(max_dist);
	const i64 min_back_dist = -static_cast<i64>(p_ip.voxel_size_units);
	const u64 min_jump_edge_len = static_cast<u64>(MAX(p_ip.voxel_size_units, 1));
	const u64 min_jump_edge_len_sq = min_jump_edge_len * min_jump_edge_len;

	Vector<u32> tested_targets;
	Vector<SortableJumpLink> collected;

	for (u32 ai = 0; ai < edges.size(); ++ai) {
		const JumpEdge &A = edges[ai];

		if ((A.edge_flags & SOURCE_JUMP_FLAG) == 0) {
			continue;
		}
		const i64 max_band = max_dist * static_cast<i64>(A.len);
		const i64 min_band = min_back_dist * static_cast<i64>(A.len);

		const i32 gx0 = to_cell_x(static_cast<i64>(MIN(A.a.x, A.b.x)) - max_dist);
		const i32 gx1 = to_cell_x(static_cast<i64>(MAX(A.a.x, A.b.x)) + max_dist);
		const i32 gz0 = to_cell_z(static_cast<i64>(MIN(A.a.z, A.b.z)) - max_dist);
		const i32 gz1 = to_cell_z(static_cast<i64>(MAX(A.a.z, A.b.z)) + max_dist);

		tested_targets.clear();

		for (i32 gz = gz0; gz <= gz1; ++gz) {
			for (i32 gx = gx0; gx <= gx1; ++gx) {
				const Vector<u32> &cell = grid[gz * GRID_DIM + gx];
				for (u32 ci = 0; ci < cell.size(); ++ci) {
					const u32 bi = cell[ci];
					if (bi == ai) {
						continue;
					}

					bool already_tested = false;
					for (u32 ti = 0; ti < tested_targets.size(); ++ti) {
						if (tested_targets[ti] == bi) {
							already_tested = true;
							break;
						}
					}
					if (already_tested) {
						continue;
					}
					tested_targets.push_back(bi);

					const JumpEdge &B = edges[bi];
					if (B.poly_idx == A.poly_idx) {
						continue;
					}

					// 1. Opposite-facing normal check (cos < -0.3).
					const i64 ndot = A.nx * B.nx + A.nz * B.nz;
					if (ndot >= 0) {
						continue;
					}
					const u64 abs_ndot = Math::uabs64(ndot);
					if (Math::mul_cmp_u128(
								Math::U128::mul_u64(abs_ndot, abs_ndot), Math::U128::from_u64(100),
								Math::U128::mul_u64(A.len_sq, B.len_sq), Math::U128::from_u64(9)) <= 0) {
						continue;
					}

					// 2. Clip B to signed-distance band [min_band, max_band] in front of A.
					const i64 dC = (static_cast<i64>(B.a.x) - A.a.x) * A.nx + (static_cast<i64>(B.a.z) - A.a.z) * A.nz;
					const i64 dD = (static_cast<i64>(B.b.x) - A.a.x) * A.nx + (static_cast<i64>(B.b.z) - A.a.z) * A.nz;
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

					// 3. Project clipped B segment onto A's tangent [0, A.len_sq].
					const i64 b_dx = static_cast<i64>(B.b.x) - B.a.x;
					const i64 b_dy = static_cast<i64>(B.b.y) - B.a.y;
					const i64 b_dz = static_cast<i64>(B.b.z) - B.a.z;

					const IPoint3 C_clip(
							B.a.x + static_cast<i32>(_jump_round_div_s128_i64(t0_q30, b_dx, Math::NP_Q30_ONE)),
							B.a.y + static_cast<i32>(_jump_round_div_s128_i64(t0_q30, b_dy, Math::NP_Q30_ONE)),
							B.a.z + static_cast<i32>(_jump_round_div_s128_i64(t0_q30, b_dz, Math::NP_Q30_ONE)));
					const IPoint3 D_clip(
							B.a.x + static_cast<i32>(_jump_round_div_s128_i64(t1_q30, b_dx, Math::NP_Q30_ONE)),
							B.a.y + static_cast<i32>(_jump_round_div_s128_i64(t1_q30, b_dy, Math::NP_Q30_ONE)),
							B.a.z + static_cast<i32>(_jump_round_div_s128_i64(t1_q30, b_dz, Math::NP_Q30_ONE)));

					const i64 dotC = (static_cast<i64>(C_clip.x) - A.a.x) * A.dx + (static_cast<i64>(C_clip.z) - A.a.z) * A.dz;
					const i64 dotD = (static_cast<i64>(D_clip.x) - A.a.x) * A.dx + (static_cast<i64>(D_clip.z) - A.a.z) * A.dz;

					const i64 raw0 = MIN(dotC, dotD);
					const i64 raw1 = MAX(dotC, dotD);
					if (raw1 <= 0 || raw0 >= static_cast<i64>(A.len_sq)) {
						continue;
					}
					const u64 d0 = static_cast<u64>(MAX(static_cast<i64>(0), raw0));
					const u64 d1 = static_cast<u64>(MIN(static_cast<i64>(A.len_sq), raw1));
					if (d1 <= d0) {
						continue;
					}
					const u64 span_d = d1 - d0;
					if (Math::U128::mul_u64(span_d, span_d) < Math::U128::mul_u64(min_jump_edge_len_sq, A.len_sq)) {
						continue;
					}

					// 4. Compute matching midpoint pair (ptA, ptB) within the overlap.
					const u64 d_mid = d0 + (span_d >> 1);
					const IPoint3 ptA(
							A.a.x + static_cast<i32>(_jump_round_div_s128_i64(static_cast<i64>(d_mid), static_cast<i64>(A.b.x) - A.a.x, A.len_sq)),
							A.a.y + static_cast<i32>(_jump_round_div_s128_i64(static_cast<i64>(d_mid), static_cast<i64>(A.b.y) - A.a.y, A.len_sq)),
							A.a.z + static_cast<i32>(_jump_round_div_s128_i64(static_cast<i64>(d_mid), static_cast<i64>(A.b.z) - A.a.z, A.len_sq)));

					const u64 b_dot_span = static_cast<u64>(raw1 - raw0);
					const i64 b_num_s = (dotD >= dotC) ? (static_cast<i64>(d_mid) - dotC) : (dotC - static_cast<i64>(d_mid));
					const u64 b_num = static_cast<u64>(MAX(static_cast<i64>(0), b_num_s));

					const IPoint3 ptB(
							C_clip.x + static_cast<i32>(_jump_round_div_s128_i64(static_cast<i64>(b_num), static_cast<i64>(D_clip.x) - C_clip.x, b_dot_span)),
							C_clip.y + static_cast<i32>(_jump_round_div_s128_i64(static_cast<i64>(b_num), static_cast<i64>(D_clip.y) - C_clip.y, b_dot_span)),
							C_clip.z + static_cast<i32>(_jump_round_div_s128_i64(static_cast<i64>(b_num), static_cast<i64>(D_clip.z) - C_clip.z, b_dot_span)));

					if (IPoint3::dist_sq_xz(ptA, ptB) > max_dist_sq) {
						continue;
					}

					// 5. Vertical jump/drop/cross validation.
					const i64 dy = static_cast<i64>(ptB.y) - ptA.y;
					u8 link_flags = 0;
					if (dy > p_min_jump_dy) {
						if (p_ip.max_jump_height_units <= 0 || dy > p_ip.max_jump_height_units) {
							continue;
						}
						link_flags = Baker::EDGE_JUMP_UP;
					} else if (dy < -p_min_jump_dy) {
						if (p_ip.max_drop_height_units > 0 && (-dy) > p_ip.max_drop_height_units) {
							continue;
						}
						link_flags = Baker::EDGE_JUMP_DOWN;
					} else {
						link_flags = Baker::EDGE_JUMP_CROSS;
					}

					// 6. Solid voxel occlusion check between ptA and ptB.
					if (!is_corridor_clear(p_baker, ptA, ptB)) {
						continue;
					}

					SortableJumpLink sjl;
					sjl.link.from_poly_vert_idx = A.poly_vert_idx;
					sjl.link.to_poly_vert_idx = B.poly_vert_idx;
					sjl.link.from_poly_idx = A.poly_idx;
					sjl.link.to_poly_idx = B.poly_idx;
					sjl.link.flags = link_flags;
					collected.push_back(sjl);
				}
			}
		}
	}

	if (collected.is_empty()) {
		return;
	}

	collected.sort();
	r_mesh.jump_links.resize(collected.size());
	for (u32 i = 0; i < collected.size(); ++i) {
		r_mesh.jump_links[i] = collected[i].link;
	}
}

} // namespace NavPhysics
