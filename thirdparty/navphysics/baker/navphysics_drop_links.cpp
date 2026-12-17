// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#include "navphysics_drop_links.h"

namespace NavPhysics {

static bool _segment_intersects_poly_xz(const IPoint3 &p_a, const IPoint3 &p_b,
		const Baker::NavMeshData &p_mesh, u32 p_poly_idx) {
	const Baker::NavPoly &poly = p_mesh.polys[p_poly_idx];
	const u32 m = poly.num_indices;
	if (m < 3) {
		return false;
	}

	u64 min_num = 0, min_den = 1;
	u64 max_num = 1, max_den = 1;

	for (u32 k = 0; k < m; ++k) {
		const IPoint3 &v0 = p_mesh.vertices[p_mesh.poly_verts[poly.first_index + k].vert];
		const IPoint3 &v1 = p_mesh.vertices[p_mesh.poly_verts[poly.first_index + ((k + 1) % m)].vert];

		const i64 fa = IPoint3::cross_xz(v0, v1, p_a);
		const i64 fb = IPoint3::cross_xz(v0, v1, p_b);

		if (fa < 0 && fb < 0) {
			return false;
		}
		if (fa >= 0 && fb >= 0) {
			continue;
		}

		if (fa < 0) {
			const u64 num = static_cast<u64>(-fa);
			const u64 den = static_cast<u64>(fb - fa);
			if (Math::U128::mul_u64(num, min_den) > Math::U128::mul_u64(min_num, den)) {
				min_num = num;
				min_den = den;
			}
		} else {
			const u64 num = static_cast<u64>(fa);
			const u64 den = static_cast<u64>(fa - fb);
			if (Math::U128::mul_u64(num, max_den) < Math::U128::mul_u64(max_num, den)) {
				max_num = num;
				max_den = den;
			}
		}

		if (Math::U128::mul_u64(min_num, max_den) > Math::U128::mul_u64(max_num, min_den)) {
			return false;
		}
	}

	return true;
}

static inline i64 _drop_round_div_bary_s128(i64 p_w1, i64 p_dy1, i64 p_w2, i64 p_dy2, u64 p_abs_area2) {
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

bool DropLinks::_find_physical_ledge(const Baker &p_baker, u32 p_span_idx, u32 p_x, u32 p_z, int p_cw_dir,
		u32 &r_edge_idx, int &r_ex, int &r_ez) {
	constexpr int CW_TO_CON[4] = { 0, 3, 1, 2 };
	constexpr int CW_DX[4] = { -1, 0, 1, 0 };
	constexpr int CW_DZ[4] = { 0, 1, 0, -1 };

	const int con_dir = CW_TO_CON[p_cw_dir];
	const int step_dx = CW_DX[p_cw_dir];
	const int step_dz = CW_DZ[p_cw_dir];

	r_edge_idx = p_span_idx;
	r_ex = static_cast<int>(p_x);
	r_ez = static_cast<int>(p_z);

	if (p_baker.parameters.erode_ledges) {
		const i32 V = p_baker.int_params_floor.voxel_size_units;
		const u32 r_vox = static_cast<u32>((p_baker.int_params_floor.agent_radius_units + V - 1) / V);
		const u32 max_steps = (2 * r_vox) + 3;
		u32 steps = 0;
		while (p_baker.open_spans[r_edge_idx].con[con_dir] != UINT32_MAX && steps < max_steps) {
			const u32 next_idx = p_baker.open_spans[r_edge_idx].con[con_dir];
			if (!p_baker.open_spans[next_idx].eroded) {
				return false;
			}
			r_edge_idx = next_idx;
			r_ex += step_dx;
			r_ez += step_dz;
			steps++;
		}
	}

	return p_baker.open_spans[r_edge_idx].con[con_dir] == UINT32_MAX;
}

bool DropLinks::is_jump_down_edge(const Baker &p_baker, u32 p_span_idx, u32 p_x, u32 p_z, int p_cw_dir, i32 p_min_jump_dy) {
	constexpr u32 grid_dim = Baker::WIDTH_VOXELS;
	constexpr int CW_DX[4] = { -1, 0, 1, 0 };
	constexpr int CW_DZ[4] = { 0, 1, 0, -1 };

	const int step_dx = CW_DX[p_cw_dir];
	const int step_dz = CW_DZ[p_cw_dir];

	u32 edge_idx = 0;
	int ex = 0;
	int ez = 0;
	if (!_find_physical_ledge(p_baker, p_span_idx, p_x, p_z, p_cw_dir, edge_idx, ex, ez)) {
		return false;
	}

	const Baker::OpenSpan &edge_span = p_baker.open_spans[edge_idx];
	const int nx = ex + step_dx;
	const int nz = ez + step_dz;
	if (nx < 0 || nx >= static_cast<int>(grid_dim) ||
			nz < 0 || nz >= static_cast<int>(grid_dim)) {
		return false;
	}

	// 1. Reject if a wall or overhang blocks the agent's body at the edge.
	const Baker::Line &nl = p_baker.voxels.get_line(static_cast<u32>(nz) * grid_dim + static_cast<u32>(nx));
	const i64 body_min = static_cast<i64>(edge_span.y) + p_baker.int_params_floor.max_kerb_units;
	const i64 body_max = static_cast<i64>(edge_span.y) + p_baker.int_params_floor.agent_height_units;
	for (u32 k = 0; k < nl.spans.size(); ++k) {
		const Baker::LSpan &ns = nl.spans[k];
		if (static_cast<i64>(ns.y_max) > body_min && static_cast<i64>(ns.y_min) < body_max) {
			return false;
		}
	}

	// 2. Require a walkable landing surface below (check 1..2 voxels out to handle sloped box sides).
	const i64 min_drop = MAX(static_cast<i64>(p_baker.int_params_floor.max_climb_units), static_cast<i64>(p_min_jump_dy));
	for (int probe = 1; probe <= 2; ++probe) {
		const int px = ex + step_dx * probe;
		const int pz = ez + step_dz * probe;
		if (px < 0 || px >= static_cast<int>(grid_dim) ||
				pz < 0 || pz >= static_cast<int>(grid_dim)) {
			break;
		}
		const Baker::OpenCell &pcell = p_baker.open_cells[static_cast<u32>(pz) * grid_dim + static_cast<u32>(px)];
		for (u32 j = 0; j < pcell.count; ++j) {
			const Baker::OpenSpan &landing = p_baker.open_spans[pcell.index + j];
			const i64 drop = static_cast<i64>(edge_span.y) - landing.y;
			if (drop > min_drop &&
					(p_baker.int_params_floor.max_drop_height_units <= 0 || drop <= p_baker.int_params_floor.max_drop_height_units)) {
				return true;
			}
		}
	}

	return false;
}

void DropLinks::collect_edge_probes(const Baker &p_baker, u32 p_span_idx, u32 p_x, u32 p_z, int p_cw_dir,
		i32 p_tile_origin_x, i32 p_tile_origin_z, i32 p_min_jump_dy,
		Vector<Baker::DropProbe> &r_probes) {
	constexpr u32 grid_dim = Baker::WIDTH_VOXELS;
	constexpr u32 CORE_MIN = Baker::CORE_MIN;
	constexpr int CW_DX[4] = { -1, 0, 1, 0 };
	constexpr int CW_DZ[4] = { 0, 1, 0, -1 };

	const int step_dx = CW_DX[p_cw_dir];
	const int step_dz = CW_DZ[p_cw_dir];
	const i32 V = p_baker.int_params_floor.voxel_size_units;

	u32 edge_idx = 0;
	int ex = 0;
	int ez = 0;
	if (!_find_physical_ledge(p_baker, p_span_idx, p_x, p_z, p_cw_dir, edge_idx, ex, ez)) {
		return;
	}

	const Baker::OpenSpan &edge_span = p_baker.open_spans[edge_idx];

	const int r_vox = (p_baker.int_params_floor.agent_radius_units > 0)
			? ((p_baker.int_params_floor.agent_radius_units + V - 1) / V)
			: 0;
	const int r_clear_units = MAX(0, p_baker.int_params_floor.agent_radius_units - (V >> 1));
	const int r_clear_vox = r_clear_units / V;
	const int r_clear_vox_sq = r_clear_vox * r_clear_vox;
	// 1.5 * r_vox + 4 covers ~1.414 * r_vox cardinal erosion on 45-degree flat roofs + contour simplification.
	const int max_probe = ((3 * r_vox + 1) / 2) + 4;

	const i64 body_min = static_cast<i64>(edge_span.y) + p_baker.int_params_floor.max_kerb_units;
	const i64 body_max = static_cast<i64>(edge_span.y) + p_baker.int_params_floor.agent_height_units;

	const IPoint3 edge_world_pos(
			p_tile_origin_x + (static_cast<i32>(p_x) - static_cast<i32>(CORE_MIN)) * V + (V >> 1) + step_dx * (V >> 1),
			p_baker.open_spans[p_span_idx].y,
			p_tile_origin_z + (static_cast<i32>(p_z) - static_cast<i32>(CORE_MIN)) * V + (V >> 1) + step_dz * (V >> 1));

	for (int probe = 1; probe <= max_probe; ++probe) {
		const int cx = ex + step_dx * probe;
		const int cz = ez + step_dz * probe;
		if (cx < 0 || cx >= static_cast<int>(grid_dim) ||
				cz < 0 || cz >= static_cast<int>(grid_dim)) {
			break;
		}

		bool blocked_horizontally = false;

		for (int dz = -r_clear_vox; dz <= r_clear_vox && !blocked_horizontally; ++dz) {
			for (int dx = -r_clear_vox; dx <= r_clear_vox; ++dx) {
				if (dx * dx + dz * dz > r_clear_vox_sq) {
					continue;
				}
				const int vx = cx + dx;
				const int vz = cz + dz;
				if (vx < 0 || vx >= static_cast<int>(grid_dim) ||
						vz < 0 || vz >= static_cast<int>(grid_dim)) {
					continue;
				}
				if ((vx - ex) * step_dx + (vz - ez) * step_dz <= 0) {
					continue;
				}

				const Baker::Line &vl = p_baker.voxels.get_line(static_cast<u32>(vz) * grid_dim + static_cast<u32>(vx));
				for (u32 k = 0; k < vl.spans.size(); ++k) {
					const Baker::LSpan &ns = vl.spans[k];
					if (static_cast<i64>(ns.y_max) > body_min && static_cast<i64>(ns.y_min) < body_max) {
						blocked_horizontally = true;
						break;
					}
				}
			}
		}

		if (blocked_horizontally) {
			break;
		}

		bool has_solid_hit = false;
		i64 highest_solid_y = INT64_MIN;
		const Baker::Line &cl = p_baker.voxels.get_line(static_cast<u32>(cz) * grid_dim + static_cast<u32>(cx));
		for (u32 k = 0; k < cl.spans.size(); ++k) {
			const Baker::LSpan &ns = cl.spans[k];
			if (static_cast<i64>(ns.y_max) <= body_min) {
				if (!has_solid_hit || static_cast<i64>(ns.y_max) > highest_solid_y) {
					highest_solid_y = ns.y_max;
					has_solid_hit = true;
				}
			}
		}

		const Baker::OpenCell &pcell = p_baker.open_cells[static_cast<u32>(cz) * grid_dim + static_cast<u32>(cx)];
		bool found_landing = false;
		i32 best_landing_y = INT32_MIN;
		for (u32 j = 0; j < pcell.count; ++j) {
			const Baker::OpenSpan &landing = p_baker.open_spans[pcell.index + j];
			if (landing.eroded) {
				continue;
			}
			const i64 drop = static_cast<i64>(edge_span.y) - landing.y;
			if (drop <= p_min_jump_dy) {
				continue;
			}
			if (p_baker.int_params_floor.max_drop_height_units > 0 && drop > p_baker.int_params_floor.max_drop_height_units) {
				continue;
			}
			if (has_solid_hit && highest_solid_y > static_cast<i64>(landing.y) + p_baker.int_params_floor.link_climb_units) {
				continue;
			}
			if (!found_landing || landing.y > best_landing_y) {
				found_landing = true;
				best_landing_y = landing.y;
			}
		}

		if (found_landing) {
			Baker::DropProbe dp;
			dp.edge_pos = edge_world_pos;
			dp.out_dx = static_cast<i8>(step_dx);
			dp.out_dz = static_cast<i8>(step_dz);
			dp.land_pos = IPoint3(
					p_tile_origin_x + (cx - static_cast<i32>(CORE_MIN)) * V + (V >> 1),
					best_landing_y,
					p_tile_origin_z + (cz - static_cast<i32>(CORE_MIN)) * V + (V >> 1));
			r_probes.push_back(dp);
		}
	}
}

void DropLinks::resolve_drop_polys(const Baker &p_baker, const Vector<Baker::DropProbe> &p_probes,
		i32 p_min_jump_dy, Baker::NavMeshData &r_mesh) {
	r_mesh.drop_edges.clear();
	r_mesh.drop_polys.clear();

	if (p_probes.is_empty() || r_mesh.polys.is_empty() || r_mesh.vertices.is_empty()) {
		return;
	}

	const u32 num_polys = r_mesh.polys.size();
	i32 min_x = r_mesh.vertices[0].x, max_x = min_x;
	i32 min_z = r_mesh.vertices[0].z, max_z = min_z;
	for (u32 i = 1; i < r_mesh.vertices.size(); ++i) {
		min_x = MIN(min_x, r_mesh.vertices[i].x);
		max_x = MAX(max_x, r_mesh.vertices[i].x);
		min_z = MIN(min_z, r_mesh.vertices[i].z);
		max_z = MAX(max_z, r_mesh.vertices[i].z);
	}

	constexpr i32 GRID_DIM = 64;
	const i64 span_x = MAX(static_cast<i64>(1), static_cast<i64>(max_x) - min_x + 1);
	const i64 span_z = MAX(static_cast<i64>(1), static_cast<i64>(max_z) - min_z + 1);
	const i64 cell_x = MAX(static_cast<i64>(1), (span_x + GRID_DIM - 1) / GRID_DIM);
	const i64 cell_z = MAX(static_cast<i64>(1), (span_z + GRID_DIM - 1) / GRID_DIM);

	auto to_cell_x = [&](i32 x) -> i32 {
		return CLAMP(static_cast<i32>((static_cast<i64>(x) - min_x) / cell_x), 0, GRID_DIM - 1);
	};
	auto to_cell_z = [&](i32 z) -> i32 {
		return CLAMP(static_cast<i32>((static_cast<i64>(z) - min_z) / cell_z), 0, GRID_DIM - 1);
	};

	struct PolyBounds {
		i32 min_x, max_x, min_z, max_z;
	};
	Vector<PolyBounds> poly_bounds;
	poly_bounds.resize(num_polys);

	Vector<Vector<u32>> poly_grid;
	poly_grid.resize(GRID_DIM * GRID_DIM);

	for (u32 p = 0; p < num_polys; ++p) {
		const Baker::NavPoly &poly = r_mesh.polys[p];
		if (poly.num_indices < 3) {
			continue;
		}
		const IPoint3 &v0 = r_mesh.vertices[r_mesh.poly_verts[poly.first_index].vert];
		PolyBounds pb{ v0.x, v0.x, v0.z, v0.z };
		for (u32 k = 1; k < poly.num_indices; ++k) {
			const IPoint3 &v = r_mesh.vertices[r_mesh.poly_verts[poly.first_index + k].vert];
			pb.min_x = MIN(pb.min_x, v.x);
			pb.max_x = MAX(pb.max_x, v.x);
			pb.min_z = MIN(pb.min_z, v.z);
			pb.max_z = MAX(pb.max_z, v.z);
		}
		poly_bounds[p] = pb;

		const i32 gx0 = to_cell_x(pb.min_x), gx1 = to_cell_x(pb.max_x);
		const i32 gz0 = to_cell_z(pb.min_z), gz1 = to_cell_z(pb.max_z);
		for (i32 gz = gz0; gz <= gz1; ++gz) {
			for (i32 gx = gx0; gx <= gx1; ++gx) {
				poly_grid[gz * GRID_DIM + gx].push_back(p);
			}
		}
	}

	Vector<Vector<u32>> probe_grid;
	probe_grid.resize(GRID_DIM * GRID_DIM);
	for (u32 i = 0; i < p_probes.size(); ++i) {
		const IPoint3 &ep = p_probes[i].edge_pos;
		probe_grid[to_cell_z(ep.z) * GRID_DIM + to_cell_x(ep.x)].push_back(i);
	}

	const u64 y_tol = static_cast<u64>(2 * p_baker.int_params_floor.max_y_deviation_units + p_baker.int_params_floor.link_climb_units);
	const i64 match_dist = static_cast<i64>(p_baker.int_params_floor.contour_max_error_units) + 2 * static_cast<i64>(p_baker.int_params_floor.voxel_size_units);
	const u64 match_dist_sq = static_cast<u64>(match_dist) * static_cast<u64>(match_dist);

	auto find_poly_at_point = [&](const IPoint3 &pt) -> u32 {
		const Vector<u32> &candidates = poly_grid[to_cell_z(pt.z) * GRID_DIM + to_cell_x(pt.x)];
		for (u32 ci = 0; ci < candidates.size(); ++ci) {
			const u32 p = candidates[ci];
			const PolyBounds &pb = poly_bounds[p];
			if (pt.x < pb.min_x || pt.x > pb.max_x || pt.z < pb.min_z || pt.z > pb.max_z) {
				continue;
			}
			const Baker::NavPoly &poly = r_mesh.polys[p];
			const IPoint3 &v0 = r_mesh.vertices[r_mesh.poly_verts[poly.first_index].vert];
			for (u32 k = 1; k + 1 < poly.num_indices; ++k) {
				const IPoint3 &v1 = r_mesh.vertices[r_mesh.poly_verts[poly.first_index + k].vert];
				const IPoint3 &v2 = r_mesh.vertices[r_mesh.poly_verts[poly.first_index + k + 1].vert];
				const i64 w2 = IPoint3::cross_xz(v0, v1, pt);
				if (w2 < 0) {
					continue;
				}
				const i64 w0 = IPoint3::cross_xz(v1, v2, pt);
				if (w0 < 0) {
					continue;
				}
				const i64 w1 = IPoint3::cross_xz(v2, v0, pt);
				if (w1 < 0) {
					continue;
				}
				const i64 tri_area2 = IPoint3::cross_xz(v0, v1, v2);
				if (tri_area2 <= 0) {
					continue;
				}
				const i64 y_poly = static_cast<i64>(v0.y) + _drop_round_div_bary_s128(w1, static_cast<i64>(v1.y) - v0.y, w2, static_cast<i64>(v2.y) - v0.y, static_cast<u64>(tri_area2));
				if (Math::uabs64(static_cast<i64>(pt.y) - y_poly) <= y_tol) {
					return p;
				}
			}
		}
		return UINT32_MAX;
	};

	Vector<u32> edge_targets;
	for (u32 p = 0; p < num_polys; ++p) {
		const Baker::NavPoly &poly = r_mesh.polys[p];
		for (u32 k = 0; k < poly.num_indices; ++k) {
			const u32 pv_idx = poly.first_index + k;
			const Baker::NavPolyVert &pv = r_mesh.poly_verts[pv_idx];
			if ((pv.edge_flags & Baker::EDGE_JUMP_DOWN) == 0) {
				continue;
			}

			const IPoint3 &A = r_mesh.vertices[pv.vert];
			const IPoint3 &B = r_mesh.vertices[r_mesh.poly_verts[poly.first_index + ((k + 1) % poly.num_indices)].vert];
			const i64 dx = static_cast<i64>(B.x) - A.x;
			const i64 dy = static_cast<i64>(B.y) - A.y;
			const i64 dz = static_cast<i64>(B.z) - A.z;
			const u64 len_sq = static_cast<u64>(dx * dx) + static_cast<u64>(dz * dz);
			if (len_sq == 0) {
				continue;
			}
			const i64 nx = dz;
			const i64 nz = -dx;

			const i32 gx0 = to_cell_x(static_cast<i32>(CLAMP(MIN(static_cast<i64>(A.x), static_cast<i64>(B.x)) - match_dist, static_cast<i64>(INT32_MIN), static_cast<i64>(INT32_MAX))));
			const i32 gx1 = to_cell_x(static_cast<i32>(CLAMP(MAX(static_cast<i64>(A.x), static_cast<i64>(B.x)) + match_dist, static_cast<i64>(INT32_MIN), static_cast<i64>(INT32_MAX))));
			const i32 gz0 = to_cell_z(static_cast<i32>(CLAMP(MIN(static_cast<i64>(A.z), static_cast<i64>(B.z)) - match_dist, static_cast<i64>(INT32_MIN), static_cast<i64>(INT32_MAX))));
			const i32 gz1 = to_cell_z(static_cast<i32>(CLAMP(MAX(static_cast<i64>(A.z), static_cast<i64>(B.z)) + match_dist, static_cast<i64>(INT32_MIN), static_cast<i64>(INT32_MAX))));

			edge_targets.clear();

			for (i32 gz = gz0; gz <= gz1; ++gz) {
				for (i32 gx = gx0; gx <= gx1; ++gx) {
					const Vector<u32> &cell_probes = probe_grid[gz * GRID_DIM + gx];
					for (u32 ci = 0; ci < cell_probes.size(); ++ci) {
						const Baker::DropProbe &dp = p_probes[cell_probes[ci]];
						if (nx * dp.out_dx + nz * dp.out_dz <= 0) {
							continue;
						}

						const i64 apx = static_cast<i64>(dp.edge_pos.x) - A.x;
						const i64 apz = static_cast<i64>(dp.edge_pos.z) - A.z;
						const i64 dot = apx * dx + apz * dz;

						u64 dist_sq = 0;
						i64 edge_y = A.y;
						if (dot <= 0) {
							dist_sq = static_cast<u64>(apx * apx) + static_cast<u64>(apz * apz);
							edge_y = A.y;
						} else if (static_cast<u64>(dot) >= len_sq) {
							const i64 bpx = static_cast<i64>(dp.edge_pos.x) - B.x;
							const i64 bpz = static_cast<i64>(dp.edge_pos.z) - B.z;
							dist_sq = static_cast<u64>(bpx * bpx) + static_cast<u64>(bpz * bpz);
							edge_y = B.y;
						} else {
							const i64 cross = apx * dz - apz * dx;
							const u64 abs_c = Math::uabs64(cross);
							const Math::U128 cross_sq = Math::U128::mul_u64(abs_c, abs_c);
							if (cross_sq > Math::U128::mul_u64(match_dist_sq, len_sq)) {
								continue;
							}
							const Math::U128 prod_y = Math::U128::mul_u64(static_cast<u64>(dot), Math::uabs64(dy));
							const u64 q_y = Math::_div_u128_u64(prod_y + Math::U128::from_u64(len_sq >> 1), len_sq);
							edge_y = static_cast<i64>(A.y) + ((dy < 0) ? -static_cast<i64>(q_y) : static_cast<i64>(q_y));
						}

						if (dist_sq > match_dist_sq || Math::uabs64(static_cast<i64>(dp.edge_pos.y) - edge_y) > y_tol) {
							continue;
						}
						if (edge_y - dp.land_pos.y <= p_min_jump_dy) {
							continue;
						}

						const u32 target_poly = find_poly_at_point(dp.land_pos);
						if (target_poly == UINT32_MAX || target_poly == p) {
							continue;
						}

						const PolyBounds &tpb = poly_bounds[target_poly];
						if (MAX(A.x, B.x) < tpb.min_x || MIN(A.x, B.x) > tpb.max_x ||
								MAX(A.z, B.z) < tpb.min_z || MIN(A.z, B.z) > tpb.max_z ||
								!_segment_intersects_poly_xz(A, B, r_mesh, target_poly)) {
							continue;
						}

						bool dup = false;
						for (u32 ti = 0; ti < edge_targets.size(); ++ti) {
							if (edge_targets[ti] == target_poly) {
								dup = true;
								break;
							}
						}
						if (!dup) {
							edge_targets.push_back(target_poly);
						}
					}
				}
			}

			if (!edge_targets.is_empty()) {
				Baker::DropEdge de;
				de.poly_vert_idx = pv_idx;
				de.poly_idx = p;
				de.first_drop_poly = r_mesh.drop_polys.size();
				de.num_drop_polys = static_cast<u16>(MIN(edge_targets.size(), static_cast<u32>(UINT16_MAX)));
				for (u32 ti = 0; ti < de.num_drop_polys; ++ti) {
					r_mesh.drop_polys.push_back(edge_targets[ti]);
				}
				r_mesh.drop_edges.push_back(de);
			}
		}
	}
}

} // namespace NavPhysics
