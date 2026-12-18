// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#include "navphysics_baker.h"
#include "navphysics_drop_links.h"
#include "navphysics_jump_links.h"
#include "navphysics_mesh_builder.h"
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

void Baker::_smooth_open_span_heights(u32 p_passes, i32 agent_height_units, i32 max_shift_units) {
	const u32 count = open_spans.size();
	if (p_passes == 0 || count == 0) {
		return;
	}

	Vector<i32> orig_y;
	Vector<i32> max_safe_y;
	Vector<i32> next_y;
	orig_y.resize(count);
	max_safe_y.resize(count);
	next_y.resize(count);

	for (u32 i = 0; i < count; ++i) {
		const OpenSpan &s = open_spans[i];
		orig_y[i] = s.y;
		if (s.height == OpenSpan::OPEN_SKY) {
			max_safe_y[i] = INT32_MAX;
		} else {
			const i64 ceil_y = static_cast<i64>(s.y) + s.height;
			const i64 safe = ceil_y - agent_height_units;
			max_safe_y[i] = (safe < s.y) ? s.y : static_cast<i32>(MIN(safe, static_cast<i64>(INT32_MAX)));
		}
	}

	for (u32 pass = 0; pass < p_passes; ++pass) {
		for (u32 i = 0; i < count; ++i) {
			const OpenSpan &s = open_spans[i];
			const i32 cy = s.y;
			i64 sum_y = static_cast<i64>(cy) * 2;
			i64 weight_sum = 2;

			// Axis-symmetric smoothing: only average along an axis when both opposite
			// neighbors are linked. Preserves linear slopes and open roof edges with
			// zero drift while smoothing local bumps, plank seams, and curvature.
			for (int axis = 0; axis < 2; ++axis) {
				const u32 c0 = s.con[axis * 2];
				const u32 c1 = s.con[axis * 2 + 1];
				if (c0 != UINT32_MAX && c1 != UINT32_MAX) {
					sum_y += static_cast<i64>(open_spans[c0].y) + static_cast<i64>(open_spans[c1].y);
					weight_sum += 2;
				}
			}

			if (weight_sum == 2) {
				next_y[i] = cy;
				continue;
			}

			const i64 half_w = weight_sum >> 1;
			const i32 avg_y = static_cast<i32>((sum_y >= 0) ? ((sum_y + half_w) / weight_sum) : ((sum_y - half_w) / weight_sum));
			const i32 min_y = static_cast<i32>(MAX(static_cast<i64>(INT32_MIN), static_cast<i64>(orig_y[i]) - max_shift_units));
			const i32 max_y = static_cast<i32>(MIN(static_cast<i64>(max_safe_y[i]), static_cast<i64>(orig_y[i]) + max_shift_units));
			next_y[i] = CLAMP(avg_y, min_y, max_y);
		}

		for (u32 i = 0; i < count; ++i) {
			open_spans[i].y = next_y[i];
		}
	}

	for (u32 i = 0; i < count; ++i) {
		OpenSpan &s = open_spans[i];
		if (s.height != OpenSpan::OPEN_SKY) {
			const i64 ceil_y = static_cast<i64>(orig_y[i]) + s.height;
			const i64 new_h = ceil_y - s.y;
			s.height = (new_h >= OpenSpan::OPEN_SKY) ? OpenSpan::OPEN_SKY : static_cast<i32>(MAX(static_cast<i64>(agent_height_units), new_h));
		}
	}
}

void Baker::DebugProbe::dump_voxels(const Baker &p_baker, const char *p_label, i32 p_tile_x, i32 p_tile_y) const {
	if (!in_tile) {
		return;
	}
	const i32 V = p_baker.int_params_floor.voxel_size_units;
	log(String("[DBG:") + p_label + "] tile=(" + p_tile_x + "," + p_tile_y + ") center_v=(" + voxel_x + "," + voxel_z + ") q=(" + center_q.x + "," + center_q.z + ") V=" + V);
	for (i32 vz = MAX(0, voxel_z - radius_vox); vz <= MIN(static_cast<i32>(WIDTH_VOXELS) - 1, voxel_z + radius_vox); ++vz) {
		for (i32 vx = MAX(0, voxel_x - radius_vox); vx <= MIN(static_cast<i32>(WIDTH_VOXELS) - 1, voxel_x + radius_vox); ++vx) {
			const Line &line = p_baker.voxels.get_line(static_cast<u32>(vz) * WIDTH_VOXELS + static_cast<u32>(vx));
			String s = String("  v(") + vx + "," + vz + "): ";
			for (u32 k = 0; k < line.spans.size(); ++k) {
				const LSpan &sp = line.spans[k];
				s += String("[") + sp.y_min + ".." + sp.y_max + " t=" + (sp.walkable_top ? 1 : 0) + "] ";
			}
			log(s);
		}
	}
}

void Baker::DebugProbe::dump_open(const Baker &p_baker, const char *p_label, i32 p_max_vox_r) const {
	if (!in_tile) {
		return;
	}
	const i32 r = MIN(radius_vox, p_max_vox_r);
	log(String("[DBG:") + p_label + "]");
	for (i32 vz = MAX(0, voxel_z - r); vz <= MIN(static_cast<i32>(WIDTH_VOXELS) - 1, voxel_z + r); ++vz) {
		for (i32 vx = MAX(0, voxel_x - r); vx <= MIN(static_cast<i32>(WIDTH_VOXELS) - 1, voxel_x + r); ++vx) {
			const OpenCell &oc = p_baker.open_cells[static_cast<u32>(vz) * WIDTH_VOXELS + static_cast<u32>(vx)];
			if (oc.count == 0) {
				continue;
			}
			String s = String("  o(") + vx + "," + vz + "): ";
			for (u32 k = 0; k < oc.count; ++k) {
				const OpenSpan &os = p_baker.open_spans[oc.index + k];
				s += String("[y=") + os.y + " h=" + os.height +
						" reg=" + os.region_id + " er=" + (os.eroded ? 1 : 0) + " kb=" + (os.is_kerb ? 1 : 0) +
						" con=(" + (os.con[0] != UINT32_MAX ? 1 : 0) + "," +
						(os.con[1] != UINT32_MAX ? 1 : 0) + "," +
						(os.con[2] != UINT32_MAX ? 1 : 0) + "," +
						(os.con[3] != UINT32_MAX ? 1 : 0) + ")] ";
			}
			log(s);
		}
	}
}

void Baker::DebugProbe::dump_region_grid(const Baker &p_baker, const char *p_label) const {
	if (!in_tile) {
		return;
	}
	log(String("[DBG:") + p_label + "] (reg_id; k=kerb, E=eroded, .=empty)");
	for (i32 vz = MAX(0, voxel_z - radius_vox); vz <= MIN(static_cast<i32>(WIDTH_VOXELS) - 1, voxel_z + radius_vox); ++vz) {
		String row = String("z=") + vz + ": ";
		for (i32 vx = MAX(0, voxel_x - radius_vox); vx <= MIN(static_cast<i32>(WIDTH_VOXELS) - 1, voxel_x + radius_vox); ++vx) {
			const OpenCell &oc = p_baker.open_cells[static_cast<u32>(vz) * WIDTH_VOXELS + static_cast<u32>(vx)];
			if (oc.count == 0) {
				row += "  .  ";
			} else {
				const OpenSpan &os = p_baker.open_spans[oc.index];
				if (os.eroded) {
					row += "  E  ";
				} else {
					row += String(os.region_id) + (os.is_kerb ? "k " : "  ");
				}
			}
		}
		log(row);
	}
}

void Baker::DebugProbe::dump_contours(const Baker &p_baker, const char *p_label) const {
	if (!in_tile) {
		return;
	}
	log(String("[DBG:") + p_label + "]");
	for (u32 ci = 0; ci < p_baker.contours.size(); ++ci) {
		const RegionContour &rc = p_baker.contours[ci];
		bool near = false;
		for (u32 vi = 0; vi < rc.verts.size(); ++vi) {
			if (is_near_local(rc.verts[vi].x, rc.verts[vi].z)) {
				near = true;
				break;
			}
		}
		if (!near) {
			continue;
		}
		log(String("  contour reg=") + rc.region_id + " verts=" + rc.verts.size());
		for (u32 vi = 0; vi < rc.verts.size(); ++vi) {
			const ContourVert &cv = rc.verts[vi];
			log(String("    v[") + vi + "]=(" +
					(tile_origin_x + cv.x) + "," + cv.y + "," + (tile_origin_z + cv.z) +
					") nreg=" + cv.neighbor_reg + " flags=" + cv.edge_flags);
		}
	}
}

void Baker::DebugProbe::dump_flagged_edges(const NavMeshData &p_mesh) const {
	if (!enabled) {
		return;
	}
	const u64 r_sq = static_cast<u64>(radius_units) * static_cast<u64>(radius_units);
	for (u32 p = 0; p < p_mesh.polys.size(); ++p) {
		const NavPoly &poly = p_mesh.polys[p];
		for (u32 k = 0; k < poly.num_indices; ++k) {
			const u32 pv_idx = poly.first_index + k;
			const NavPolyVert &pv = p_mesh.poly_verts[pv_idx];
			if (pv.edge_flags == EDGE_NONE) {
				continue;
			}
			const IPoint3 &a = p_mesh.vertices[pv.vert];
			const IPoint3 &b = p_mesh.vertices[p_mesh.poly_verts[poly.first_index + ((k + 1) % poly.num_indices)].vert];
			const i64 mx = ((static_cast<i64>(a.x) + b.x) >> 1) - center_q.x;
			const i64 mz = ((static_cast<i64>(a.z) + b.z) >> 1) - center_q.z;
			if (static_cast<u64>(mx * mx) + static_cast<u64>(mz * mz) > r_sq) {
				continue;
			}
			u32 jl_start = 0;
			u32 jl_cnt = 0;
			if (p_mesh.find_first_jump_link(pv_idx, jl_start) != nullptr) {
				while (jl_start + jl_cnt < p_mesh.jump_links.size() &&
						p_mesh.jump_links[jl_start + jl_cnt].from_poly_vert_idx == pv_idx) {
					jl_cnt++;
				}
			}
			const DropEdge *de = p_mesh.find_drop_edge(pv_idx);
			log(String("  flagged edge p=") + p + " pv=" + pv_idx +
					" (" + a.x + "," + a.y + "," + a.z + ")->(" + b.x + "," + b.y + "," + b.z + ")" +
					" flags=" + pv.edge_flags +
					" jump_links=" + jl_cnt +
					" drop_polys=" + (de ? de->num_drop_polys : 0));
		}
	}
}

void Baker::_promote_wall_top_open_spans(i32 agent_height_units, i32 link_climb_units) {
	if (!parameters.promote_wall_tops) {
		return;
	}

	const u32 grid_dim = WIDTH_VOXELS;
	constexpr int dx[4] = { -1, 1, 0, 0 };
	constexpr int dz[4] = { 0, 0, -1, 1 };

	struct ExtraWallTop {
		OpenSpan span;
		i32 next = -1;
	};

	Vector<i32> cell_head;
	cell_head.resize(NUM_VOXELS);
	for (u32 i = 0; i < NUM_VOXELS; ++i) {
		cell_head[i] = -1;
	}
	Vector<ExtraWallTop> extras;

	for (u32 z = 0; z < grid_dim; ++z) {
		for (u32 x = 0; x < grid_dim; ++x) {
			const u32 cid = z * grid_dim + x;
			const Line &l = voxels.get_line(cid);
			const u32 scount = l.spans.size();

			for (u32 i = 0; i < scount; ++i) {
				const LSpan &sp = l.spans[i];
				if (sp.walkable_top) {
					continue;
				}

				const i64 next_ceil_y = (i + 1 < scount) ? static_cast<i64>(l.spans[i + 1].y_min) : INT64_MAX;
				const i64 clearance = (next_ceil_y == INT64_MAX) ? INT64_MAX : (next_ceil_y - sp.y_max);
				if (clearance < agent_height_units) {
					continue;
				}

				// Skip if an OpenSpan already exists near this height in the column.
				bool overlaps = false;
				const OpenCell &cell = open_cells[cid];
				for (u32 oi = 0; oi < cell.count; ++oi) {
					if (Math::uabs64(static_cast<i64>(open_spans[cell.index + oi].y) - sp.y_max) < static_cast<u64>(agent_height_units)) {
						overlaps = true;
						break;
					}
				}
				if (!overlaps) {
					for (i32 ei = cell_head[cid]; ei != -1; ei = extras[ei].next) {
						if (Math::uabs64(static_cast<i64>(extras[ei].span.y) - sp.y_max) < static_cast<u64>(agent_height_units)) {
							overlaps = true;
							break;
						}
					}
				}
				if (overlaps) {
					continue;
				}

				// Reject steep cliff/wall faces that continue upward in an adjacent column
				// so only actual top edges (poles, fences, wires, wall caps) are promoted.
				bool backed_by_higher_wall = false;
				const i64 wall_min = static_cast<i64>(sp.y_max) + link_climb_units;
				const i64 wall_max = static_cast<i64>(sp.y_max) + agent_height_units;
				for (int dir = 0; dir < 4 && !backed_by_higher_wall; ++dir) {
					const int nx = static_cast<int>(x) + dx[dir];
					const int nz = static_cast<int>(z) + dz[dir];
					if (nx < 0 || nx >= static_cast<int>(grid_dim) ||
							nz < 0 || nz >= static_cast<int>(grid_dim)) {
						continue;
					}
					const Line &nl = voxels.get_line(static_cast<u32>(nz) * grid_dim + static_cast<u32>(nx));
					for (u32 k = 0; k < nl.spans.size(); ++k) {
						const LSpan &ns = nl.spans[k];
						if (static_cast<i64>(ns.y_max) > wall_min && static_cast<i64>(ns.y_min) < wall_max) {
							backed_by_higher_wall = true;
							break;
						}
					}
				}
				if (backed_by_higher_wall) {
					continue;
				}

				OpenSpan ws;
				ws.y = sp.y_max;
				ws.height = (clearance >= OpenSpan::OPEN_SKY) ? OpenSpan::OPEN_SKY : static_cast<i32>(clearance);
				ws.is_kerb = false; // Physical ledge so _dilate_ledge_open_spans fills/widens it.
				const i32 new_idx = static_cast<i32>(extras.size());
				extras.push_back({ ws, cell_head[cid] });
				cell_head[cid] = new_idx;
			}
		}
	}

	if (extras.is_empty()) {
		return;
	}

	Vector<OpenSpan> rebuilt;
	rebuilt.resize(open_spans.size() + extras.size());
	u32 write_idx = 0;
	for (u32 cid = 0; cid < NUM_VOXELS; ++cid) {
		OpenCell &cell = open_cells[cid];
		const u32 old_idx = cell.index;
		const u32 old_cnt = cell.count;
		cell.index = write_idx;
		for (u32 i = 0; i < old_cnt; ++i) {
			rebuilt[write_idx++] = open_spans[old_idx + i];
		}
		for (i32 ei = cell_head[cid]; ei != -1; ei = extras[ei].next) {
			rebuilt[write_idx++] = extras[ei].span;
			cell.count++;
		}
	}
	open_spans = rebuilt;
}

void Baker::_promote_kerb_open_spans(i32 agent_height_units, i32 link_climb_units, i32 max_kerb_units) {
	if (max_kerb_units <= 0 || open_spans.is_empty()) {
		return;
	}

	const u32 grid_dim = WIDTH_VOXELS;
	constexpr int dx[4] = { -1, 1, 0, 0 };
	constexpr int dz[4] = { 0, 0, -1, 1 };
	constexpr int opp_dir[4] = { 1, 0, 3, 2 };

	struct ExtraKerb {
		OpenSpan span;
		i32 next = -1;
	};

	Vector<i32> cell_head;
	cell_head.resize(NUM_VOXELS);
	for (u32 i = 0; i < NUM_VOXELS; ++i) {
		cell_head[i] = -1;
	}
	Vector<ExtraKerb> extras;

	auto has_overlapping_span = [&](u32 cid, i64 cand_y) -> bool {
		const OpenCell &cell = open_cells[cid];
		for (u32 oi = 0; oi < cell.count; ++oi) {
			if (Math::uabs64(static_cast<i64>(open_spans[cell.index + oi].y) - cand_y) < static_cast<u64>(agent_height_units)) {
				return true;
			}
		}
		for (i32 ei = cell_head[cid]; ei != -1; ei = extras[ei].next) {
			if (Math::uabs64(static_cast<i64>(extras[ei].span.y) - cand_y) < static_cast<u64>(agent_height_units)) {
				return true;
			}
		}
		return false;
	};

	for (u32 z = 1; z + 1 < grid_dim; ++z) {
		for (u32 x = 1; x + 1 < grid_dim; ++x) {
			const u32 cid = z * grid_dim + x;
			const Line &l = voxels.get_line(cid);
			const u32 scount = l.spans.size();

			for (u32 i = 0; i < scount; ++i) {
				const LSpan &sp = l.spans[i];
				if (sp.walkable_top) {
					continue;
				}

				const i64 next_ceil_y = (i + 1 < scount) ? static_cast<i64>(l.spans[i + 1].y_min) : INT64_MAX;
				const i64 kerb_clearance = (next_ceil_y == INT64_MAX) ? INT64_MAX : (next_ceil_y - sp.y_max);
				if (kerb_clearance < agent_height_units) {
					continue;
				}

				if (has_overlapping_span(cid, sp.y_max)) {
					continue;
				}

				bool has_seam = false;
				i32 best_seam_y = 0;
				u64 best_seam_dy = UINT64_MAX;
				bool has_kerb = false;

				// Evaluate all 4 directions so a seam on one axis always takes priority over a 1-sided kerb on the other.
				for (int dir = 0; dir < 4; ++dir) {
					const u32 nx = static_cast<u32>(static_cast<int>(x) + dx[dir]);
					const u32 nz = static_cast<u32>(static_cast<int>(z) + dz[dir]);
					const OpenCell &nc = open_cells[nz * grid_dim + nx];

					const int odir = opp_dir[dir];
					const u32 ox = static_cast<u32>(static_cast<int>(x) + dx[odir]);
					const u32 oz = static_cast<u32>(static_cast<int>(z) + dz[odir]);
					const OpenCell &oc = open_cells[oz * grid_dim + ox];
					const Line &ol = voxels.get_line(oz * grid_dim + ox);

					for (u32 j = 0; j < nc.count; ++j) {
						const OpenSpan &ns = open_spans[nc.index + j];
						if (static_cast<i64>(sp.y_max) < static_cast<i64>(ns.y) - link_climb_units ||
								static_cast<i64>(sp.y_max) > static_cast<i64>(ns.y) + max_kerb_units) {
							continue;
						}

						const i64 ns_ceil = (ns.height == OpenSpan::OPEN_SKY) ? INT64_MAX : (static_cast<i64>(ns.y) + ns.height);
						if (ns_ceil != INT64_MAX && ns_ceil < static_cast<i64>(sp.y_max) + agent_height_units) {
							continue;
						}

						// 1. Check if the opposite side also has a walkable floor within link_climb_units -> seam cap.
						//    Only check dir < odir (i.e. -X/+X once and -Z/+Z once) to avoid testing pairs twice.
						if (dir == 0 || dir == 2) {
							for (u32 oj = 0; oj < oc.count; ++oj) {
								const OpenSpan &opp_ns = open_spans[oc.index + oj];
								if (static_cast<i64>(sp.y_max) < static_cast<i64>(opp_ns.y) - link_climb_units ||
										static_cast<i64>(sp.y_max) > static_cast<i64>(opp_ns.y) + max_kerb_units) {
									continue;
								}

								const u64 floor_dy = Math::uabs64(static_cast<i64>(ns.y) - opp_ns.y);
								if (floor_dy > static_cast<u64>(link_climb_units)) {
									continue;
								}

								const i32 cand_seam_y = static_cast<i32>((static_cast<i64>(ns.y) + opp_ns.y) >> 1);
								const i64 req_head = MAX(static_cast<i64>(sp.y_max), static_cast<i64>(cand_seam_y)) + agent_height_units;

								const i64 seam_clearance = (next_ceil_y == INT64_MAX) ? INT64_MAX : (next_ceil_y - cand_seam_y);
								if (seam_clearance < agent_height_units) {
									continue;
								}
								if (ns_ceil != INT64_MAX && ns_ceil < req_head) {
									continue;
								}
								const i64 opp_ceil = (opp_ns.height == OpenSpan::OPEN_SKY) ? INT64_MAX : (static_cast<i64>(opp_ns.y) + opp_ns.height);
								if (opp_ceil != INT64_MAX && opp_ceil < req_head) {
									continue;
								}
								if (has_overlapping_span(cid, cand_seam_y)) {
									continue;
								}

								if (!has_seam || floor_dy < best_seam_dy) {
									has_seam = true;
									best_seam_y = cand_seam_y;
									best_seam_dy = floor_dy;
								}
							}
						}

						// 2. Otherwise check if this is a valid 1-sided kerb/wire (not the foot of a taller wall/slope).
						if (!has_seam && !has_kerb) {
							const i64 opp_wall_min = static_cast<i64>(ns.y) + max_kerb_units;
							const i64 opp_head_max = static_cast<i64>(sp.y_max) + agent_height_units;
							bool backed_by_tall_wall = false;
							for (u32 ok = 0; ok < ol.spans.size(); ++ok) {
								const LSpan &os = ol.spans[ok];
								if (static_cast<i64>(os.y_max) > opp_wall_min && static_cast<i64>(os.y_min) < opp_head_max) {
									backed_by_tall_wall = true;
									break;
								}
							}
							if (!backed_by_tall_wall) {
								has_kerb = true;
							}
						}
					}
				}

				if (has_seam) {
					const i64 seam_clearance = (next_ceil_y == INT64_MAX) ? INT64_MAX : (next_ceil_y - best_seam_y);
					OpenSpan ks;
					ks.y = best_seam_y;
					ks.height = (seam_clearance >= OpenSpan::OPEN_SKY) ? OpenSpan::OPEN_SKY : static_cast<i32>(seam_clearance);
					ks.is_kerb = false;
					const i32 new_idx = static_cast<i32>(extras.size());
					extras.push_back({ ks, cell_head[cid] });
					cell_head[cid] = new_idx;
				} else if (has_kerb) {
					OpenSpan ks;
					ks.y = sp.y_max;
					ks.height = (kerb_clearance >= OpenSpan::OPEN_SKY) ? OpenSpan::OPEN_SKY : static_cast<i32>(kerb_clearance);
					ks.is_kerb = true;
					const i32 new_idx = static_cast<i32>(extras.size());
					extras.push_back({ ks, cell_head[cid] });
					cell_head[cid] = new_idx;
				}
			}
		}
	}

	if (extras.is_empty()) {
		return;
	}

	Vector<OpenSpan> rebuilt;
	rebuilt.resize(open_spans.size() + extras.size());
	u32 write_idx = 0;
	for (u32 cid = 0; cid < NUM_VOXELS; ++cid) {
		OpenCell &cell = open_cells[cid];
		const u32 old_idx = cell.index;
		const u32 old_cnt = cell.count;
		cell.index = write_idx;
		for (u32 i = 0; i < old_cnt; ++i) {
			rebuilt[write_idx++] = open_spans[old_idx + i];
		}
		for (i32 ei = cell_head[cid]; ei != -1; ei = extras[ei].next) {
			rebuilt[write_idx++] = extras[ei].span;
			cell.count++;
		}
	}
	open_spans = rebuilt;
}

void Baker::_dilate_ledge_open_spans(const IntParameters &p_ip, bool p_is_ceiling) {
	if (p_ip.ledge_boost_milli < ERODE_UNIT || open_spans.is_empty()) {
		return;
	}

	const i32 boost_radius_milli = p_ip.ledge_boost_milli;
	const i32 agent_height_units = p_ip.agent_height_units;
	const i32 link_climb_units = p_ip.link_climb_units;
	const i32 merge_eps_units = p_ip.merge_eps_units;

	const u32 grid_dim = WIDTH_VOXELS;
	constexpr int dx[4] = { -1, 1, 0, 0 };
	constexpr int dz[4] = { 0, 0, -1, 1 };

	const i64 raw_unwalk_tol = MIN(static_cast<i64>(p_ip.wall_eps_units), static_cast<i64>(p_ip.voxel_size_units) >> 1);
	const i64 unwalk_tol = MAX(static_cast<i64>(merge_eps_units), MIN(raw_unwalk_tol, static_cast<i64>(link_climb_units)));

	struct BoostSlot {
		i32 y = 0;
		i32 dist = 0;
		i32 min_y = INT32_MIN;
		i32 max_y = INT32_MAX;
		i64 lowest_above = INT64_MAX;
		i32 next = -1;
	};

	struct BoostNode {
		u32 x = 0;
		u32 z = 0;
		u32 slot_idx = 0;
		i32 dist = 0;
	};

	Vector<i32> cell_head;
	cell_head.resize(NUM_VOXELS);
	for (u32 i = 0; i < NUM_VOXELS; ++i) {
		cell_head[i] = -1;
	}

	Vector<BoostSlot> slots;
	Vector<BoostNode> heap;

	auto heap_push = [&](const BoostNode &p_node) {
		u32 idx = heap.size();
		heap.push_back(p_node);
		while (idx > 0) {
			const u32 parent = (idx - 1) >> 1;
			if (heap[parent].dist <= heap[idx].dist) {
				break;
			}
			const BoostNode tmp = heap[parent];
			heap[parent] = heap[idx];
			heap[idx] = tmp;
			idx = parent;
		}
	};

	auto heap_pop = [&]() -> BoostNode {
		const BoostNode top = heap[0];
		const u32 last = heap.size() - 1;
		if (last > 0) {
			heap[0] = heap[last];
		}
		heap.remove(last);
		u32 idx = 0;
		const u32 sz = heap.size();
		while (true) {
			const u32 left = (idx << 1) + 1;
			if (left >= sz) {
				break;
			}
			const u32 right = left + 1;
			const u32 smallest = (right < sz && heap[right].dist < heap[left].dist) ? right : left;
			if (heap[idx].dist <= heap[smallest].dist) {
				break;
			}
			const BoostNode tmp = heap[idx];
			heap[idx] = heap[smallest];
			heap[smallest] = tmp;
			idx = smallest;
		}
		return top;
	};

	// 1. Seed from physical (non-kerb) open spans.
	for (u32 z = 0; z < grid_dim; ++z) {
		for (u32 x = 0; x < grid_dim; ++x) {
			const u32 cid = z * grid_dim + x;
			const OpenCell &cell = open_cells[cid];
			for (u32 i = 0; i < cell.count; ++i) {
				const OpenSpan &os = open_spans[cell.index + i];
				if (os.is_kerb) {
					continue;
				}
				const i32 sy = os.y;
				const i64 lowest_above = (os.height == OpenSpan::OPEN_SKY) ? INT64_MAX : (static_cast<i64>(os.y) + os.height);
				const u32 slot_idx = slots.size();
				slots.push_back({ sy, 0, sy, sy, lowest_above, cell_head[cid] });
				cell_head[cid] = static_cast<i32>(slot_idx);
				heap_push({ x, z, slot_idx, 0 });
			}
		}
	}

	if (heap.is_empty()) {
		return;
	}

	// 2. Dilate outward, ignoring lower/upper walkable layers outside link_climb_units.
	auto try_boost_cell = [&](i32 nx_i, i32 nz_i, i32 sy, i32 ndist, bool &r_passable) -> void {
		r_passable = false;
		if (nx_i < 0 || nx_i >= static_cast<i32>(grid_dim) ||
				nz_i < 0 || nz_i >= static_cast<i32>(grid_dim)) {
			return;
		}

		const u32 nx = static_cast<u32>(nx_i);
		const u32 nz = static_cast<u32>(nz_i);
		const u32 n_cid = nz * grid_dim + nx;

		i32 match_si = -1;
		bool has_conflict = false;
		const u64 conflict_dist = p_is_ceiling
				? static_cast<u64>(agent_height_units)
				: static_cast<u64>(p_ip.max_kerb_units);

		for (i32 si = cell_head[n_cid]; si != -1; si = slots[si].next) {
			const u64 dy = Math::uabs64(static_cast<i64>(slots[si].y) - sy);
			if (dy <= static_cast<u64>(link_climb_units)) {
				match_si = si;
				break;
			}
			if (p_is_ceiling) {
				if (dy < conflict_dist) {
					has_conflict = true;
				}
			} else {
				// Don't dilate over walkable surfaces within max_kerb_units (since those
				// surfaces are not eroded away from the step), while still allowing
				// dilation over deeper drops (> max_kerb_units, e.g. roofs over planks).
				if (dy <= conflict_dist) {
					has_conflict = true;
				}
			}
		}
		if (match_si != -1) {
			r_passable = true;
			if (slots[match_si].dist == 0 || ndist >= slots[match_si].dist) {
				return;
			}
		} else if (has_conflict) {
			return;
		} else if (!p_is_ceiling) {
			// Do not duplicate promoted kerb caps at the same height.
			const OpenCell &nc = open_cells[n_cid];
			for (u32 oi = 0; oi < nc.count; ++oi) {
				const OpenSpan &nos = open_spans[nc.index + oi];
				if (nos.is_kerb && Math::uabs64(static_cast<i64>(nos.y) - sy) <= static_cast<u64>(p_ip.max_kerb_units)) {
					return;
				}
			}
		}

		const Line &nl = voxels.get_line(n_cid);
		bool blocked = false;
		i64 lowest_above = INT64_MAX;
		i32 min_safe_y = INT32_MIN;
		const i64 body_min_walk = static_cast<i64>(sy) + link_climb_units;
		const i64 body_min_unwalk = static_cast<i64>(sy) + unwalk_tol;
		const i64 body_max = static_cast<i64>(sy) + agent_height_units;

		for (u32 k = 0; k < nl.spans.size(); ++k) {
			const LSpan &ns = nl.spans[k];
			const i64 f_ymin = p_is_ceiling ? -static_cast<i64>(ns.y_max) : static_cast<i64>(ns.y_min);
			const i64 f_ymax = p_is_ceiling ? -static_cast<i64>(ns.y_min) : static_cast<i64>(ns.y_max);
			const bool same_walkable = p_is_ceiling ? ns.walkable_bottom : ns.walkable_top;

			if (!same_walkable && f_ymax > body_min_unwalk && f_ymin < body_max) {
				blocked = true;
				break;
			}
			if (same_walkable && f_ymax > body_min_walk && f_ymin < body_max) {
				blocked = true;
				break;
			}
			if (!same_walkable && f_ymax <= body_min_unwalk && f_ymax > min_safe_y) {
				min_safe_y = static_cast<i32>(f_ymax);
			}
			if (f_ymin >= body_max && f_ymin < lowest_above) {
				lowest_above = f_ymin;
			}
		}
		if (blocked) {
			return;
		}

		const i64 effective_floor = MAX(static_cast<i64>(sy), static_cast<i64>(min_safe_y));
		const i64 clearance = (lowest_above == INT64_MAX) ? INT64_MAX : (lowest_above - effective_floor);
		if (clearance < agent_height_units) {
			return;
		}

		const i32 max_safe_y = (lowest_above == INT64_MAX)
				? INT32_MAX
				: static_cast<i32>(CLAMP(lowest_above - agent_height_units, static_cast<i64>(INT32_MIN), static_cast<i64>(INT32_MAX)));

		r_passable = true;
		if (match_si != -1) {
			slots[match_si].y = sy;
			slots[match_si].dist = ndist;
			slots[match_si].min_y = min_safe_y;
			slots[match_si].max_y = max_safe_y;
			slots[match_si].lowest_above = lowest_above;
			heap_push({ nx, nz, static_cast<u32>(match_si), ndist });
			return;
		}

		const u32 new_slot_idx = slots.size();
		slots.push_back({ sy, ndist, min_safe_y, max_safe_y, lowest_above, cell_head[n_cid] });
		cell_head[n_cid] = static_cast<i32>(new_slot_idx);
		heap_push({ nx, nz, new_slot_idx, ndist });
	};

	while (!heap.is_empty()) {
		const BoostNode curr = heap_pop();
		if (curr.dist > slots[curr.slot_idx].dist) {
			continue;
		}

		const i32 sy = slots[curr.slot_idx].y;
		const i32 ndist = curr.dist + ERODE_UNIT;
		if (ndist > boost_radius_milli) {
			continue;
		}

		bool card_pass[4] = { false, false, false, false };
		for (int dir = 0; dir < 4; ++dir) {
			const i32 nx = static_cast<i32>(curr.x) + dx[dir];
			const i32 nz = static_cast<i32>(curr.z) + dz[dir];
			try_boost_cell(nx, nz, sy, ndist, card_pass[dir]);
		}

		const i32 ddist = curr.dist + ERODE_DIAG;
		if (ddist <= boost_radius_milli) {
			for (int ix = 0; ix < 2; ++ix) {
				if (!card_pass[ix]) {
					continue;
				}
				for (int iz = 2; iz < 4; ++iz) {
					if (!card_pass[iz]) {
						continue;
					}
					bool dummy_pass = false;
					try_boost_cell(static_cast<i32>(curr.x) + dx[ix] + dx[iz],
							static_cast<i32>(curr.z) + dz[ix] + dz[iz],
							sy, ddist, dummy_pass);
				}
			}
		}
	}

	// 3. Prune unsupported spikes/peninsulas, smooth dilated heights, and re-prune.
	struct DilatedSlotRef {
		u32 x = 0;
		u32 z = 0;
		u32 slot_idx = 0;
	};

	Vector<DilatedSlotRef> dilated_refs;
	Vector<bool> slot_alive;
	slot_alive.resize(slots.size());
	for (u32 si = 0; si < slots.size(); ++si) {
		slot_alive[si] = true;
	}
	for (u32 z = 0; z < grid_dim; ++z) {
		for (u32 x = 0; x < grid_dim; ++x) {
			const u32 cid = z * grid_dim + x;
			for (i32 si = cell_head[cid]; si != -1; si = slots[si].next) {
				if (slots[si].dist > 0) {
					dilated_refs.push_back({ x, z, static_cast<u32>(si) });
				}
			}
		}
	}

	if (dilated_refs.is_empty()) {
		return;
	}

	auto has_compatible_neighbor = [&](i32 nx, i32 nz, i32 ref_y, u64 max_dy) -> bool {
		if (nx < 0 || nx >= static_cast<i32>(grid_dim) ||
				nz < 0 || nz >= static_cast<i32>(grid_dim)) {
			return false;
		}
		const u32 n_cid = static_cast<u32>(nz) * grid_dim + static_cast<u32>(nx);
		for (i32 nsi = cell_head[n_cid]; nsi != -1; nsi = slots[nsi].next) {
			if (!slot_alive[nsi]) {
				continue;
			}
			if (Math::uabs64(static_cast<i64>(slots[nsi].y) - ref_y) <= max_dy) {
				return true;
			}
		}
		return false;
	};

	/////
	const u64 smooth_max_dy = p_is_ceiling
			? static_cast<u64>(link_climb_units)
			: MAX(static_cast<u64>(link_climb_units),
					  MIN(static_cast<u64>(link_climb_units) * 2, static_cast<u64>(p_ip.max_kerb_units)));
	Vector<u32> to_prune;

	auto prune_unsupported = [&](int p_max_passes, u64 p_card_dy, u64 p_diag_dy) {
		for (int pass = 0; pass < p_max_passes; ++pass) {
			to_prune.clear();
			for (u32 ri = 0; ri < dilated_refs.size(); ++ri) {
				const DilatedSlotRef &ref = dilated_refs[ri];
				if (!slot_alive[ref.slot_idx]) {
					continue;
				}
				const i32 cy = slots[ref.slot_idx].y;
				const i32 x = static_cast<i32>(ref.x);
				const i32 z = static_cast<i32>(ref.z);

				const bool has_nx = has_compatible_neighbor(x - 1, z, cy, p_card_dy);
				const bool has_px = has_compatible_neighbor(x + 1, z, cy, p_card_dy);
				const bool has_nz = has_compatible_neighbor(x, z - 1, cy, p_card_dy);
				const bool has_pz = has_compatible_neighbor(x, z + 1, cy, p_card_dy);

				bool supported = false;
				if (has_nx && has_nz && has_compatible_neighbor(x - 1, z - 1, cy, p_diag_dy)) {
					supported = true;
				} else if (has_px && has_nz && has_compatible_neighbor(x + 1, z - 1, cy, p_diag_dy)) {
					supported = true;
				} else if (has_nx && has_pz && has_compatible_neighbor(x - 1, z + 1, cy, p_diag_dy)) {
					supported = true;
				} else if (has_px && has_pz && has_compatible_neighbor(x + 1, z + 1, cy, p_diag_dy)) {
					supported = true;
				}

				if (!supported) {
					to_prune.push_back(ref.slot_idx);
				}
			}

			if (to_prune.is_empty()) {
				break;
			}
			for (u32 pi = 0; pi < to_prune.size(); ++pi) {
				slot_alive[to_prune[pi]] = false;
			}
		}
	};

	// Pre-smoothing prune: strip isolated leaks while keeping Voronoi slope seams alive to be blended.
	prune_unsupported(32, smooth_max_dy, smooth_max_dy * 2);

	Vector<i32> next_y;
	next_y.resize(slots.size());
	for (u32 si = 0; si < slots.size(); ++si) {
		next_y[si] = slots[si].y;
	}

	constexpr int SMOOTH_PASSES = 12;
	for (int pass = 0; pass < SMOOTH_PASSES; ++pass) {
		for (u32 z = 0; z < grid_dim; ++z) {
			for (u32 x = 0; x < grid_dim; ++x) {
				const u32 cid = z * grid_dim + x;
				for (i32 si = cell_head[cid]; si != -1; si = slots[si].next) {
					if (slots[si].dist == 0 || !slot_alive[si]) {
						continue;
					}
					const i32 cy = slots[si].y;
					i64 sum_y = cy;
					i64 weight_sum = 1;

					for (int dir = 0; dir < 4; ++dir) {
						const i32 nx = static_cast<i32>(x) + dx[dir];
						const i32 nz = static_cast<i32>(z) + dz[dir];
						if (nx < 0 || nx >= static_cast<i32>(grid_dim) ||
								nz < 0 || nz >= static_cast<i32>(grid_dim)) {
							continue;
						}
						const u32 n_cid = static_cast<u32>(nz) * grid_dim + static_cast<u32>(nx);
						i32 best_nsi = -1;
						u64 best_dy = UINT64_MAX;
						for (i32 nsi = cell_head[n_cid]; nsi != -1; nsi = slots[nsi].next) {
							if (!slot_alive[nsi]) {
								continue;
							}
							const u64 ndy = Math::uabs64(static_cast<i64>(slots[nsi].y) - cy);
							if (ndy <= smooth_max_dy && ndy < best_dy) {
								best_dy = ndy;
								best_nsi = nsi;
							}
						}
						if (best_nsi != -1) {
							const i64 w = (slots[best_nsi].dist == 0) ? 2 : 1;
							sum_y += static_cast<i64>(slots[best_nsi].y) * w;
							weight_sum += w;
						}
					}

					const i64 half_w = weight_sum >> 1;
					const i32 avg_y = static_cast<i32>((sum_y >= 0) ? ((sum_y + half_w) / weight_sum) : ((sum_y - half_w) / weight_sum));
					next_y[si] = CLAMP(avg_y, slots[si].min_y, slots[si].max_y);
				}
			}
		}
		for (u32 si = 0; si < slots.size(); ++si) {
			if (slots[si].dist > 0 && slot_alive[si]) {
				slots[si].y = next_y[si];
			}
		}
	}

	// Post-smoothing prune: enforce link_climb_units compatibility with the 2x2 neighborhood.
	prune_unsupported(32, static_cast<u64>(link_climb_units), static_cast<u64>(link_climb_units) * 2);

#if 0
	struct DilatedSlotRef {
		u32 x = 0;
		u32 z = 0;
		u32 slot_idx = 0;
	};

	Vector<DilatedSlotRef> dilated_refs;
	Vector<bool> slot_alive;
	slot_alive.resize(slots.size());
	for (u32 si = 0; si < slots.size(); ++si) {
		slot_alive[si] = true;
	}
	for (u32 z = 0; z < grid_dim; ++z) {
		for (u32 x = 0; x < grid_dim; ++x) {
			const u32 cid = z * grid_dim + x;
			for (i32 si = cell_head[cid]; si != -1; si = slots[si].next) {
				if (slots[si].dist > 0) {
					dilated_refs.push_back({ x, z, static_cast<u32>(si) });
				}
			}
		}
	}

	if (dilated_refs.is_empty()) {
		return;
	}

	auto has_compatible_neighbor = [&](i32 nx, i32 nz, i32 ref_y, u64 max_dy) -> bool {
		if (nx < 0 || nx >= static_cast<i32>(grid_dim) ||
				nz < 0 || nz >= static_cast<i32>(grid_dim)) {
			return false;
		}
		const u32 n_cid = static_cast<u32>(nz) * grid_dim + static_cast<u32>(nx);
		for (i32 nsi = cell_head[n_cid]; nsi != -1; nsi = slots[nsi].next) {
			if (!slot_alive[nsi]) {
				continue;
			}
			if (Math::uabs64(static_cast<i64>(slots[nsi].y) - ref_y) <= max_dy) {
				return true;
			}
		}
		return false;
	};

	const u64 card_prune_dy = static_cast<u64>(link_climb_units);
	const u64 diag_prune_dy = static_cast<u64>(link_climb_units) * 2;
	Vector<u32> to_prune;

	auto prune_unsupported = [&](int p_max_passes) {
		for (int pass = 0; pass < p_max_passes; ++pass) {
			to_prune.clear();
			for (u32 ri = 0; ri < dilated_refs.size(); ++ri) {
				const DilatedSlotRef &ref = dilated_refs[ri];
				if (!slot_alive[ref.slot_idx]) {
					continue;
				}
				const i32 cy = slots[ref.slot_idx].y;
				const i32 x = static_cast<i32>(ref.x);
				const i32 z = static_cast<i32>(ref.z);

				const bool has_nx = has_compatible_neighbor(x - 1, z, cy, card_prune_dy);
				const bool has_px = has_compatible_neighbor(x + 1, z, cy, card_prune_dy);
				const bool has_nz = has_compatible_neighbor(x, z - 1, cy, card_prune_dy);
				const bool has_pz = has_compatible_neighbor(x, z + 1, cy, card_prune_dy);

				bool supported = false;
				if (has_nx && has_nz && has_compatible_neighbor(x - 1, z - 1, cy, diag_prune_dy)) {
					supported = true;
				} else if (has_px && has_nz && has_compatible_neighbor(x + 1, z - 1, cy, diag_prune_dy)) {
					supported = true;
				} else if (has_nx && has_pz && has_compatible_neighbor(x - 1, z + 1, cy, diag_prune_dy)) {
					supported = true;
				} else if (has_px && has_pz && has_compatible_neighbor(x + 1, z + 1, cy, diag_prune_dy)) {
					supported = true;
				}

				if (!supported) {
					to_prune.push_back(ref.slot_idx);
				}
			}

			if (to_prune.is_empty()) {
				break;
			}
			for (u32 pi = 0; pi < to_prune.size(); ++pi) {
				slot_alive[to_prune[pi]] = false;
			}
		}
	};

	prune_unsupported(32);

	const u64 smooth_max_dy = static_cast<u64>(link_climb_units);
	Vector<i32> next_y;
	next_y.resize(slots.size());
	for (u32 si = 0; si < slots.size(); ++si) {
		next_y[si] = slots[si].y;
	}

	constexpr int SMOOTH_PASSES = 6;
	for (int pass = 0; pass < SMOOTH_PASSES; ++pass) {
		for (u32 z = 0; z < grid_dim; ++z) {
			for (u32 x = 0; x < grid_dim; ++x) {
				const u32 cid = z * grid_dim + x;
				for (i32 si = cell_head[cid]; si != -1; si = slots[si].next) {
					if (slots[si].dist == 0 || !slot_alive[si]) {
						continue;
					}
					const i32 cy = slots[si].y;
					i64 sum_y = cy;
					i64 weight_sum = 1;

					for (int dir = 0; dir < 4; ++dir) {
						const i32 nx = static_cast<i32>(x) + dx[dir];
						const i32 nz = static_cast<i32>(z) + dz[dir];
						if (nx < 0 || nx >= static_cast<i32>(grid_dim) ||
								nz < 0 || nz >= static_cast<i32>(grid_dim)) {
							continue;
						}
						const u32 n_cid = static_cast<u32>(nz) * grid_dim + static_cast<u32>(nx);
						for (i32 nsi = cell_head[n_cid]; nsi != -1; nsi = slots[nsi].next) {
							if (!slot_alive[nsi]) {
								continue;
							}
							if (Math::uabs64(static_cast<i64>(slots[nsi].y) - cy) <= smooth_max_dy) {
								const i64 w = (slots[nsi].dist == 0) ? 2 : 1;
								sum_y += static_cast<i64>(slots[nsi].y) * w;
								weight_sum += w;
								break;
							}
						}
					}

					const i64 half_w = weight_sum >> 1;
					const i32 avg_y = static_cast<i32>((sum_y >= 0) ? ((sum_y + half_w) / weight_sum) : ((sum_y - half_w) / weight_sum));
					next_y[si] = CLAMP(avg_y, slots[si].min_y, slots[si].max_y);
				}
			}
		}
		for (u32 si = 0; si < slots.size(); ++si) {
			if (slots[si].dist > 0 && slot_alive[si]) {
				slots[si].y = next_y[si];
			}
		}
	}

	prune_unsupported(32);
#endif

	// 4. Rebuild open_spans with surviving dilated spans appended per cell.
	u32 dilated_count = 0;
	for (u32 ri = 0; ri < dilated_refs.size(); ++ri) {
		if (slot_alive[dilated_refs[ri].slot_idx]) {
			dilated_count++;
		}
	}
	if (dilated_count == 0) {
		return;
	}

	Vector<OpenSpan> rebuilt;
	rebuilt.resize(open_spans.size() + dilated_count);
	u32 write_idx = 0;
	for (u32 cid = 0; cid < NUM_VOXELS; ++cid) {
		OpenCell &cell = open_cells[cid];
		const u32 old_idx = cell.index;
		const u32 old_cnt = cell.count;
		cell.index = write_idx;
		for (u32 i = 0; i < old_cnt; ++i) {
			rebuilt[write_idx++] = open_spans[old_idx + i];
		}
		for (i32 si = cell_head[cid]; si != -1; si = slots[si].next) {
			if (slots[si].dist == 0 || !slot_alive[si]) {
				continue;
			}
			OpenSpan os;
			os.y = slots[si].y;
			if (slots[si].lowest_above == INT64_MAX) {
				os.height = OpenSpan::OPEN_SKY;
			} else {
				const i64 h = slots[si].lowest_above - os.y;
				os.height = (h >= OpenSpan::OPEN_SKY) ? OpenSpan::OPEN_SKY : static_cast<i32>(MAX(static_cast<i64>(agent_height_units), h));
			}
			rebuilt[write_idx++] = os;
			cell.count++;
		}
	}
	open_spans = rebuilt;
}

void Baker::_merge_small_regions(u32 min_region_area) {
	if (min_region_area <= 1 || open_spans.is_empty()) {
		return;
	}

	bool merged_any = true;
	while (merged_any) {
		merged_any = false;

		u16 max_reg = 0;
		for (u32 z = CORE_MIN; z < CORE_MAX; ++z) {
			for (u32 x = CORE_MIN; x < CORE_MAX; ++x) {
				const OpenCell &cell = open_cells[z * WIDTH_VOXELS + x];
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
				const OpenCell &cell = open_cells[z * WIDTH_VOXELS + x];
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
					const OpenCell &cell = open_cells[z * WIDTH_VOXELS + x];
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

void Baker::_trace_region_contours(Vector<RegionContour> &out_contours, bool p_mark_jump_down,
		i32 p_tile_origin_x, i32 p_tile_origin_z,
		i32 p_min_jump_dy, Vector<DropProbe> *r_drop_probes) {
	const u32 grid_dim = WIDTH_VOXELS;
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

				/////

				u32 curr_idx = start_idx;
				u32 curr_x = x;
				u32 curr_z = z;
				int cw_dir = start_cw;

				const u32 max_steps = open_spans.size() * 4 + 4;
				u32 steps = 0;

				do {
					if (++steps > max_steps) {
						log(String("Baker::_trace_region_contours exceeded max_steps for region ") + reg);
						contour.verts.clear();
						break;
					}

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
								const u32 n_ab_opp = open_spans[n_ab].con[dir_a ^ 1];
								if (n_ab_opp != UINT32_MAX) {
									corner_y = MAX(corner_y, open_spans[n_ab_opp].y);
								}
							}
						}
						const u32 n_b = curr_span.con[dir_b];
						if (n_b != UINT32_MAX) {
							corner_y = MAX(corner_y, open_spans[n_b].y);
							const u32 n_ba = open_spans[n_b].con[dir_a];
							if (n_ba != UINT32_MAX) {
								corner_y = MAX(corner_y, open_spans[n_ba].y);
								const u32 n_ba_opp = open_spans[n_ba].con[dir_b ^ 1];
								if (n_ba_opp != UINT32_MAX) {
									corner_y = MAX(corner_y, open_spans[n_ba_opp].y);
								}
							}
						}

						v.y = corner_y;
						v.neighbor_reg = n_reg;

						v.edge_flags = 0;
						if (p_mark_jump_down && n_reg == 0 && DropLinks::is_jump_down_edge(*this, curr_idx, curr_x, curr_z, cw_dir, p_min_jump_dy)) {
							v.edge_flags |= EDGE_JUMP_DOWN;
							if (r_drop_probes != nullptr) {
								DropLinks::collect_edge_probes(*this, curr_idx, curr_x, curr_z, cw_dir,
										p_tile_origin_x, p_tile_origin_z, p_min_jump_dy, *r_drop_probes);
							}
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

#if 0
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
								const u32 n_ab_opp = open_spans[n_ab].con[dir_a ^ 1];
								if (n_ab_opp != UINT32_MAX) {
									corner_y = MAX(corner_y, open_spans[n_ab_opp].y);
								}
							}
						}
						const u32 n_b = curr_span.con[dir_b];
						if (n_b != UINT32_MAX) {
							corner_y = MAX(corner_y, open_spans[n_b].y);
							const u32 n_ba = open_spans[n_b].con[dir_a];
							if (n_ba != UINT32_MAX) {
								corner_y = MAX(corner_y, open_spans[n_ba].y);
								const u32 n_ba_opp = open_spans[n_ba].con[dir_b ^ 1];
								if (n_ba_opp != UINT32_MAX) {
									corner_y = MAX(corner_y, open_spans[n_ba_opp].y);
								}
							}
						}

						v.y = corner_y;
						v.neighbor_reg = n_reg;

						v.edge_flags = 0;
						if (p_mark_jump_down && n_reg == 0 && DropLinks::is_jump_down_edge(*this, curr_idx, curr_x, curr_z, cw_dir, p_min_jump_dy)) {
							v.edge_flags |= EDGE_JUMP_DOWN;
							if (r_drop_probes != nullptr) {
								DropLinks::collect_edge_probes(*this, curr_idx, curr_x, curr_z, cw_dir,
										p_tile_origin_x, p_tile_origin_z, p_min_jump_dy, *r_drop_probes);
							}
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
#endif

				if (p_mark_jump_down && contour.verts.size() >= 3) {
					const u32 vn = contour.verts.size();
					const u64 one_vox_sq = static_cast<u64>(V) * static_cast<u64>(V);
					for (u32 k = 0; k < vn; ++k) {
						ContourVert &vc = contour.verts[k];
						const ContourVert &vp = contour.verts[(k + vn - 1) % vn];
						const ContourVert &vx = contour.verts[(k + 1) % vn];
						if (vc.neighbor_reg != 0 || vp.neighbor_reg != 0 || vx.neighbor_reg != 0) {
							continue;
						}
						const i64 ddx = static_cast<i64>(vc.x) - vp.x;
						const i64 ddz = static_cast<i64>(vc.z) - vp.z;
						if (static_cast<u64>(ddx * ddx) + static_cast<u64>(ddz * ddz) > one_vox_sq) {
							continue;
						}
						const bool prev_down = (vp.edge_flags & EDGE_JUMP_DOWN) != 0;
						const bool curr_down = (vc.edge_flags & EDGE_JUMP_DOWN) != 0;
						const bool next_down = (vx.edge_flags & EDGE_JUMP_DOWN) != 0;
						if (prev_down && next_down && !curr_down) {
							vc.edge_flags |= EDGE_JUMP_DOWN;
						} else if (!prev_down && !next_down && curr_down) {
							vc.edge_flags &= ~EDGE_JUMP_DOWN;
						}
					}
				}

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

	const u32 grid_dim = WIDTH_VOXELS;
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
	const u32 grid_dim = WIDTH_VOXELS;
	static_assert(WIDTH_VOXELS < 512, "Check next_region_id for overflow.");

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

void Baker::_link_open_spans(i32 agent_height_units, i32 agent_max_climb_units, i32 max_kerb_units) {
	const u32 grid_dim = WIDTH_VOXELS;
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

						const i32 climb_limit = (span.is_kerb || nspan.is_kerb)
								? MAX(agent_max_climb_units, max_kerb_units)
								: agent_max_climb_units;
						const u64 dy = Math::uabs64(static_cast<i64>(nspan.y) - span.y);
						if (dy > static_cast<u64>(climb_limit)) {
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

	// Enforce reciprocal symmetry: A->con[dir] == B implies B->con[opp_dir] == A.
	// Prevents non-reciprocal links between stacked layers from breaking monotone
	// regions or causing an infinite loop in _trace_region_contours.
	constexpr int opp_dir[4] = { 1, 0, 3, 2 };
	for (u32 i = 0; i < open_spans.size(); ++i) {
		for (int dir = 0; dir < 4; ++dir) {
			const u32 n_idx = open_spans[i].con[dir];
			if (n_idx != UINT32_MAX && open_spans[n_idx].con[opp_dir[dir]] != i) {
				open_spans[i].con[dir] = UINT32_MAX;
			}
		}
	}
}

void Baker::_build_open_spans(i32 agent_height_units, bool is_ceiling) {
	const u32 grid_dim = WIDTH_VOXELS;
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
	parameters.max_y_deviation = CLAMP(parameters.max_y_deviation, min_y_dev, parameters.agent_height * static_cast<freal>(0.5));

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

	// The -1 has no effect on performance (as this is a float calculation anyway, and a fixed addition),
	// and the -1 can prevent subtle overflow if we use bitpacking to store vertices.
	const i32 half_range = (1 << (parameters.quantize_bits)) - 1;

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
	const freal max_kerb_world = MAX(static_cast<freal>(0.02), parameters.max_kerb);
	int_params_floor.max_kerb_units = MAX(int_params_floor.wall_eps_units, MIN(to_units_pos(max_kerb_world, 1), MAX(1, int_params_floor.agent_height_units / 2)));
	int_params_floor.contour_max_error_units = MAX(1, static_cast<i32>(std::llround(static_cast<f64>(parameters.contour_max_error_voxels) * voxel_size_units)));
	int_params_floor.contour_max_edge_len_units = (parameters.contour_max_edge_length > 0) ? to_units_pos(parameters.contour_max_edge_length, voxel_size_units) : 0;
	int_params_floor.cos_max_slope_sq_q30 = Math::cos_deg_to_sq_q30(parameters.walkable_slope);
	int_params_floor.min_sin_sq_q30 = Math::sin_to_sq_q30(static_cast<freal>(1.5e-3));

	const i32 jump_erode_pad = parameters.erode_ledges ? (2 * int_params_floor.agent_radius_units) : int_params_floor.agent_radius_units;
	int_params_floor.max_jump_distance_units = (parameters.max_jump_distance > 0)
			? (to_units_pos(parameters.max_jump_distance, 1) + jump_erode_pad)
			: 0;

	const freal floor_boost = parameters.erode_ledges
			? static_cast<freal>(0.0)
			: MIN(MAX(static_cast<freal>(0.0), parameters.ledge_boost), MAX(static_cast<freal>(0.0), parameters.agent_radius));
	int_params_floor.ledge_boost_milli = (floor_boost > 0)
			? MIN(static_cast<i32>(std::llround((static_cast<f64>(floor_boost) / static_cast<f64>(parameters.voxel_cell_size)) * ERODE_UNIT)), 16 * ERODE_UNIT)
			: 0;

	int_params_ceiling = int_params_floor;
	int_params_ceiling.agent_radius_units = 0;
	int_params_ceiling.erode_radius_milli = 0;
	int_params_ceiling.max_climb_units = to_units_pos(parameters_ceiling.max_climb, 1);
	int_params_ceiling.link_climb_units = int_params_ceiling.max_climb_units;
	int_params_ceiling.max_y_deviation_units = to_units_pos(parameters_ceiling.max_y_deviation, 1);
	int_params_ceiling.cos_max_slope_sq_q30 = Math::cos_deg_to_sq_q30(parameters_ceiling.walkable_slope);

	const freal ceil_boost = MAX(static_cast<freal>(0.0), parameters.ledge_boost);
	int_params_ceiling.ledge_boost_milli = (ceil_boost > 0)
			? MIN(static_cast<i32>(std::llround((static_cast<f64>(ceil_boost) / static_cast<f64>(parameters.voxel_cell_size)) * ERODE_UNIT)), 16 * ERODE_UNIT)
			: 0;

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
	data.tile_width_units = static_cast<i32>(TILE_CORE_VOXELS) * voxel_size_units;
	data.tile_margin_units = static_cast<i32>(TILE_MARGIN_VOXELS) * voxel_size_units;
	data.tile_width_expanded_units = static_cast<i32>(WIDTH_VOXELS) * voxel_size_units;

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
		r_mesh.bound.aabb = world_aabb;
		r_mesh.bound.quantize_bits = parameters.quantize_bits;
		r_mesh.bound.quantize_half_range = half_range;
		r_mesh.bound.quantize_scale_64 = q_scale;
		r_mesh.bound.quantize_inv_scale_64 = q_inv_scale;
		r_mesh.bound.prepare();
	};
	init_mesh_meta(r_out_floor_mesh);
	init_mesh_meta(r_out_ceiling_mesh);

	MeshBuilder::WeldMap weld_map_floor;
	MeshBuilder::WeldMap weld_map_ceiling;
	MeshBuilder mesh_builder;

	const i32 post_fallback_y_dev = to_units_pos(static_cast<freal>(0.05), 1);
	const i32 min_jump_dy = MAX(post_fallback_y_dev, int_params_floor.max_climb_units / 2);
	Vector<DropProbe> drop_probes;

	// 6. Bake tiles.
	// Make sure the solid grid is ready to take incoming tiles.
	solid_grid.init(data.tile_dims.x, data.tile_dims.y);

	const u32 floor_smooth_passes = (parameters.height_smooth_radius > 0 && parameters.voxel_cell_size > 0)
			? static_cast<u32>(CLAMP(std::llround(static_cast<f64>(parameters.height_smooth_radius) / static_cast<f64>(parameters.voxel_cell_size)), 0LL, 16LL))
			: 0u;

	// Uncomment with Godot world X, Y, Z to inspect a coordinate:
	dbg.reset();
	//dbg.setup(FPoint3(-15.23f, 4.366f, 53.265f), 4, raw_center, q_scale, voxel_size_units);

	for (i32 y = 0; y < data.tile_dims.y; y++) {
		for (i32 x = 0; x < data.tile_dims.x; x++) {
			Tile &tile = data.get_tile(IPoint2(x, y));

			dbg.begin_tile(tile.rect, CORE_MIN, voxel_size_units);
			voxels.clear();
			_bake_tile(tile, p_indices, q_verts, tri_material_flags);

			voxels.clear();
			_bake_tile(tile, p_indices, q_verts, tri_material_flags);

			// Bake to the solid grid.
			for (u32 lz = CORE_MIN; lz < CORE_MAX; ++lz) {
				const u32 gz = static_cast<u32>(y) * TILE_CORE_VOXELS + (lz - CORE_MIN);
				for (u32 lx = CORE_MIN; lx < CORE_MAX; ++lx) {
					const u32 gx = static_cast<u32>(x) * TILE_CORE_VOXELS + (lx - CORE_MIN);
					const Line &line = voxels.get_line(lz * WIDTH_VOXELS + lx);
					if (line.spans.is_empty()) {
						continue;
					}
					OpenCell &sc = solid_grid.cells[gz * solid_grid.width + gx];
					sc.index = solid_grid.spans.size();
					sc.count = line.spans.size();
					for (u32 k = 0; k < line.spans.size(); ++k) {
						solid_grid.spans.push_back({ line.spans[k].y_min, line.spans[k].y_max });
					}
				}
			}

			for (u32 ceiling_run = 0; ceiling_run < 2; ceiling_run++) {
				const bool is_ceiling = (ceiling_run != 0);
				const IntParameters &curr_ip = is_ceiling ? int_params_ceiling : int_params_floor;

				_build_open_spans(curr_ip.agent_height_units, is_ceiling);
				if (!is_ceiling) {
					_promote_wall_top_open_spans(curr_ip.agent_height_units, curr_ip.link_climb_units);
					_promote_kerb_open_spans(curr_ip.agent_height_units, curr_ip.link_climb_units, curr_ip.max_kerb_units);
				}
				if (curr_ip.ledge_boost_milli >= ERODE_UNIT) {
					_dilate_ledge_open_spans(curr_ip, is_ceiling);
				}
				_link_open_spans(curr_ip.agent_height_units, curr_ip.link_climb_units,
						is_ceiling ? curr_ip.link_climb_units : curr_ip.max_kerb_units);

				_erode_walkable_area(curr_ip.erode_radius_milli, curr_ip.agent_height_units, curr_ip.max_kerb_units, is_ceiling);
				if (!is_ceiling && floor_smooth_passes > 0) {
					_smooth_open_span_heights(floor_smooth_passes, curr_ip.agent_height_units,
							MAX(curr_ip.max_y_deviation_units, curr_ip.max_kerb_units));
				}

				_build_regions_monotone();
				_merge_small_regions(16);

				if (!is_ceiling) {
					dbg.dump_region_grid(*this, "region_grid");
				}

				_trace_region_contours(contours, !is_ceiling,
						tile.rect.position.x, tile.rect.position.y,
						min_jump_dy, is_ceiling ? nullptr : &drop_probes);

				if (!is_ceiling) {
					dbg.dump_contours(*this, "contours_raw");
				}

				for (u32 i = 0; i < contours.size(); ++i) {
					mesh_builder.simplify_contour(contours[i],
							data.tile_width_units,
							curr_ip.contour_max_error_units,
							curr_ip.max_y_deviation_units,
							curr_ip.contour_max_edge_len_units);
				}

				if (!is_ceiling) {
					dbg.dump_contours(*this, "contours_simp");
				}

				mesh_builder.build_tile_polygons(
						this,
						contours,
						is_ceiling ? r_out_ceiling_mesh : r_out_floor_mesh,
						is_ceiling ? weld_map_ceiling : weld_map_floor,
						tile.rect.position.x,
						tile.rect.position.y,
						parameters.max_verts_per_poly,
						curr_ip.max_y_deviation_units,
						curr_ip.link_climb_units,
						curr_ip.min_sin_sq_q30);
			}
		}
	}

	// 7. Integer post-processing (T-junction removal, strict convexity, vertex cap, sliver cleanup, jump-up edges).
	const i32 post_xz_eps = to_units_pos(static_cast<freal>(1e-3), 1);
	const u32 post_min_sin_sq_q30 = Math::sin_to_sq_q30(static_cast<freal>(1e-3));
	const i32 post_min_edge_len = to_units_pos(static_cast<freal>(1e-3), 1);
	const i32 post_min_altitude = to_units_pos(static_cast<freal>(1e-3), 1);
	const i32 post_min_collapse_len = to_units_pos(static_cast<freal>(0.01), 1);

	const u64 min_newell_len_units = static_cast<u64>(MAX(1LL, static_cast<i64>(std::llround(0.01 * q_scale * q_scale))));
	const Math::U128 post_min_normal_len_sq = Math::U128::mul_u64(min_newell_len_units, min_newell_len_units);

	for (u32 n = 0; n < 2; n++) {
		const bool is_ceiling = (n == 1);
		const Parameters &curr_parameters = is_ceiling ? parameters_ceiling : parameters;
		const IntParameters &curr_ip = is_ceiling ? int_params_ceiling : int_params_floor;

		const i32 post_y_eps = curr_ip.max_y_deviation_units + curr_ip.merge_eps_units;

		NavMeshData &mesh = is_ceiling ? r_out_ceiling_mesh : r_out_floor_mesh;
		PostProcess pp;

		// In Baker::bake, inside `for (u32 n = 0; n < 2; n++)` for `!is_ceiling`:
		if (!is_ceiling) {
			log(String("[PolyCount] pre_pp=") + mesh.polys.size());
		}

		const Baker::DebugProbe *pp_dbg = (!is_ceiling && dbg.enabled) ? &dbg : nullptr;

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
				post_min_collapse_len,
				data.grid_origin_xz.x,
				data.grid_origin_xz.y,
				data.tile_width_units,
				curr_ip.merge_eps_units,
				pp_dbg);

		if (!is_ceiling) {
			log(String("[PolyCount] post_pp=") + mesh.polys.size());

			if (pp_dbg) {
#ifdef NP_DEV_ENABLED
				pp.debug_dump_near(mesh, "final_floor", dbg.center_q.x, dbg.center_q.z, dbg.radius_units);
#endif
				dbg.dump_flagged_edges(mesh);
			}
		}

		const bool has_jumps = (curr_ip.max_jump_height_units > 0) ||
				(curr_parameters.max_drop_height >= 0) ||
				(curr_ip.max_jump_distance_units > 0);
		if (!is_ceiling && has_jumps) {
			const i32 ledge_erode_pad = curr_parameters.erode_ledges ? curr_ip.agent_radius_units : 0;
			const i32 drop_xz_dist = curr_ip.agent_radius_units + ledge_erode_pad + ((5 * curr_ip.voxel_size_units + 1) / 2);
			const i32 min_jump_dy = MAX(post_fallback_y_dev, curr_ip.max_climb_units / 2);
			const i32 split_margin = MAX(2 * curr_ip.voxel_size_units, curr_ip.agent_radius_units / 2);

			pp.mark_jump_edges(
					this,
					mesh,
					curr_ip.max_jump_height_units,
					curr_ip.max_drop_height_units,
					min_jump_dy,
					curr_ip.max_jump_distance_units,
					drop_xz_dist,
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

			log(String("[PolyCount] post_mark_jump=") + mesh.polys.size());

#ifdef NP_DEV_ENABLED
			PostProcess::validate_mesh(mesh, "after_jump_up", true, post_min_edge_len, post_min_altitude, post_min_sin_sq_q30);
#endif
		}

		if (!is_ceiling) {
			DropLinks::resolve_drop_polys(*this, drop_probes, min_jump_dy, mesh);
			if (curr_ip.max_jump_distance_units > 0) {
				JumpLinks::resolve_jump_links(*this, curr_ip, min_jump_dy, mesh);
			}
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
