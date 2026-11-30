// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#include "navphysics_post_process.h"

namespace NavPhysics {

#ifdef NP_DEV_ENABLED

bool PostProcess::validate_mesh(const Baker::NavMeshData &p_mesh, const char *p_stage,
		bool p_require_strict_convex, freal p_min_edge_len, freal p_min_altitude, freal p_min_sin_angle) {
	u32 bad_count = 0;

	for (u32 p = 0; p < p_mesh.polys.size(); ++p) {
		const Baker::NavPoly &poly = p_mesh.polys[p];
		const u32 m = poly.num_indices;
		if (m < 3) {
			log(String("[Validate:") + p_stage + "] poly " + p + " has < 3 verts (" + m + ")");
			bad_count++;
			continue;
		}

		// 1. Duplicate vertex indices in the same poly
		bool dup_vert = false;
		for (u32 i = 0; i < m && !dup_vert; ++i) {
			const u32 vi = p_mesh.poly_verts[poly.first_index + i].vert;
			for (u32 j = i + 1; j < m; ++j) {
				if (vi == p_mesh.poly_verts[poly.first_index + j].vert) {
					dup_vert = true;
					break;
				}
			}
		}

		// 2. Signed area (CW in XZ => area2 > 0), min edge length, max edge length
		freal area2 = 0;
		freal min_edge_sq = FLT_MAX;
		freal max_edge_sq = 0;
		for (u32 i = 0; i < m; ++i) {
			const FPoint3 &a = p_mesh.vertices[p_mesh.poly_verts[poly.first_index + i].vert];
			const FPoint3 &b = p_mesh.vertices[p_mesh.poly_verts[poly.first_index + ((i + 1) % m)].vert];
			area2 += (a.x * b.z - b.x * a.z);

			const freal dx = b.x - a.x;
			const freal dz = b.z - a.z;
			const freal len_sq = dx * dx + dz * dz;
			if (len_sq < min_edge_sq) {
				min_edge_sq = len_sq;
			}
			if (len_sq > max_edge_sq) {
				max_edge_sq = len_sq;
			}
		}

		const freal min_edge = std::sqrt(min_edge_sq);
		const freal max_edge = std::sqrt(max_edge_sq);
		const freal altitude = (max_edge > static_cast<freal>(1e-8)) ? (area2 / max_edge) : static_cast<freal>(0.0);

		// 3. Convexity / collinearity check
		freal min_sin = FLT_MAX;
		for (u32 i = 0; i < m; ++i) {
			const FPoint3 &a = p_mesh.vertices[p_mesh.poly_verts[poly.first_index + ((i + m - 1) % m)].vert];
			const FPoint3 &b = p_mesh.vertices[p_mesh.poly_verts[poly.first_index + i].vert];
			const FPoint3 &c = p_mesh.vertices[p_mesh.poly_verts[poly.first_index + ((i + 1) % m)].vert];

			const freal abx = b.x - a.x, abz = b.z - a.z;
			const freal bcx = c.x - b.x, bcz = c.z - b.z;
			const freal lab = std::sqrt(abx * abx + abz * abz);
			const freal lbc = std::sqrt(bcx * bcx + bcz * bcz);
			if (lab > static_cast<freal>(1e-8) && lbc > static_cast<freal>(1e-8)) {
				const freal sin_turn = (abx * bcz - abz * bcx) / (lab * lbc);
				if (sin_turn < min_sin) {
					min_sin = sin_turn;
				}
			} else {
				min_sin = -1.0;
			}
		}

		const freal sin_thresh = p_require_strict_convex ? p_min_sin_angle : static_cast<freal>(-1e-4);
		if (dup_vert || area2 <= static_cast<freal>(1e-7) || min_edge < p_min_edge_len ||
				altitude < p_min_altitude || min_sin <= sin_thresh) {
			if (bad_count < 10) { // Avoid log spam
				const FPoint3 &p0 = p_mesh.vertices[p_mesh.poly_verts[poly.first_index].vert];
				log(String("[Validate:") + p_stage + "] bad poly " + p +
						" verts=" + m +
						" dup=" + (dup_vert ? 1 : 0) +
						" area2=" + area2 +
						" min_edge=" + min_edge +
						" alt=" + altitude +
						" min_sin=" + min_sin +
						" near=(" + p0.x + "," + p0.y + "," + p0.z + ")");
			}
			bad_count++;
		}

		FPoint3 newell(0, 0, 0);
		for (u32 i = 0; i < m; ++i) {
			const FPoint3 &pi = p_mesh.vertices[p_mesh.poly_verts[poly.first_index + i].vert];
			const FPoint3 &pj = p_mesh.vertices[p_mesh.poly_verts[poly.first_index + ((i + 1) % m)].vert];
			newell.x += (pi.z + pj.z) * (pj.y - pi.y);
			newell.y += (pi.x + pj.x) * (pj.z - pi.z);
			newell.z += (pi.y + pj.y) * (pj.x - pi.x);
		}
		const freal newell_len_sq = newell.length_squared();

		if (newell_len_sq <= (freal)Math::NP_NEWELL_NORMAL_THRESHOLD) {
			log(String("[Validate:") + p_stage + "] poly " + p + " failed newell check (" + m + ")");
			bad_count++;
		}
	}

	//if (bad_count > 0) {
	{
		log(String("[Validate:") + p_stage + "] TOTAL polys : " + p_mesh.polys.size() + ", TOTAL bad polys: " + bad_count);
	}
	return bad_count == 0;
}

void PostProcess::debug_dump_near(const Baker::NavMeshData &p_mesh, const char *p_stage,
		freal p_cx, freal p_cz, freal p_radius) const {
	const freal r_sq = p_radius * p_radius;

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
			const FPoint3 &v = p_mesh.vertices[p_mesh.poly_verts[poly.first_index + k].vert];
			const freal dx = v.x - p_cx, dz = v.z - p_cz;
			if (dx * dx + dz * dz <= r_sq) {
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
			const FPoint3 &v = p_mesh.vertices[vi];
			const bool open = (directed_edges.count(_make_edge_key(vj, vi)) == 0);
			s += String("[") + vi + ":(" + v.x + "," + v.y + "," + v.z + ")" + (open ? " OPEN" : "") + "] ";
		}
		log(s);
	}
}

#endif

void PostProcess::_calc_poly_metrics_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts,
		bool &r_dup_vert, freal &r_newell_len_sq, freal &r_area2,
		freal &r_min_edge, freal &r_altitude, freal &r_min_sin) const {
	const u32 m = p_poly.size();
	r_dup_vert = false;
	r_newell_len_sq = 0;
	r_area2 = 0;
	r_min_edge = FLT_MAX;
	r_altitude = 0;
	r_min_sin = FLT_MAX;

	if (m < 3) {
		r_min_edge = 0;
		r_min_sin = static_cast<freal>(-1.0);
		return;
	}

	for (u32 i = 0; i < m && !r_dup_vert; ++i) {
		for (u32 j = i + 1; j < m; ++j) {
			if (p_poly[i].vert == p_poly[j].vert) {
				r_dup_vert = true;
				break;
			}
		}
	}

	freal max_edge_sq = 0;
	freal min_edge_sq = FLT_MAX;
	FPoint3 newell(0, 0, 0);

	for (u32 i = 0; i < m; ++i) {
		const FPoint3 &a = p_verts[p_poly[i].vert];
		const FPoint3 &b = p_verts[p_poly[(i + 1) % m].vert];
		r_area2 += (a.x * b.z - b.x * a.z);

		const freal dx = b.x - a.x;
		const freal dz = b.z - a.z;
		const freal len_sq = dx * dx + dz * dz;
		if (len_sq < min_edge_sq) {
			min_edge_sq = len_sq;
		}
		if (len_sq > max_edge_sq) {
			max_edge_sq = len_sq;
		}

		newell.x += (a.z + b.z) * (b.y - a.y);
		newell.y += (a.x + b.x) * (b.z - a.z);
		newell.z += (a.y + b.y) * (b.x - a.x);
	}

	r_newell_len_sq = newell.length_squared();
	r_min_edge = std::sqrt(min_edge_sq);
	const freal max_edge = std::sqrt(max_edge_sq);
	r_altitude = (max_edge > static_cast<freal>(1e-8)) ? (r_area2 / max_edge) : static_cast<freal>(0);

	for (u32 i = 0; i < m; ++i) {
		const FPoint3 &a = p_verts[p_poly[(i + m - 1) % m].vert];
		const FPoint3 &b = p_verts[p_poly[i].vert];
		const FPoint3 &c = p_verts[p_poly[(i + 1) % m].vert];
		const freal abx = b.x - a.x, abz = b.z - a.z;
		const freal bcx = c.x - b.x, bcz = c.z - b.z;
		const freal lab = std::sqrt(abx * abx + abz * abz);
		const freal lbc = std::sqrt(bcx * bcx + bcz * bcz);
		if (lab <= static_cast<freal>(1e-8) || lbc <= static_cast<freal>(1e-8)) {
			r_min_sin = static_cast<freal>(-1.0);
			break;
		}
		const freal sin_turn = (abx * bcz - abz * bcx) / (lab * lbc);
		if (sin_turn < r_min_sin) {
			r_min_sin = sin_turn;
		}
	}
}

bool PostProcess::_is_poly_coplanar_y(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts,
		freal p_max_y_deviation) const {
	const u32 m = p_poly.size();
	if (m <= 3) {
		return true;
	}
	const FPoint3 &p0 = p_verts[p_poly[0].vert];
	const FPoint3 &p1 = p_verts[p_poly[1].vert];
	const FPoint3 &p2 = p_verts[p_poly[2].vert];
	const freal ux = p1.x - p0.x, uy = p1.y - p0.y, uz = p1.z - p0.z;
	const freal vx = p2.x - p0.x, vy = p2.y - p0.y, vz = p2.z - p0.z;
	freal nx = uy * vz - uz * vy;
	freal ny = uz * vx - ux * vz;
	freal nz = ux * vy - uy * vx;
	const freal len = std::sqrt(nx * nx + ny * ny + nz * nz);
	if (len <= static_cast<freal>(1e-6) || std::abs(ny) <= static_cast<freal>(1e-5) * len) {
		return false;
	}
	nx /= len;
	ny /= len;
	nz /= len;
	for (u32 i = 3; i < m; ++i) {
		const FPoint3 &p = p_verts[p_poly[i].vert];
		const freal dist = std::abs(nx * (p.x - p0.x) + ny * (p.y - p0.y) + nz * (p.z - p0.z));
		if (dist > p_max_y_deviation) {
			return false;
		}
	}
	return true;
}

bool PostProcess::_is_poly_valid_strict(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts,
		freal p_max_y_deviation, freal p_min_edge_len, freal p_min_altitude, freal p_min_sin_angle) const {
	bool dup = false;
	freal newell_sq = 0, area2 = 0, min_edge = 0, alt = 0, min_sin = 0;
	_calc_poly_metrics_xz(p_poly, p_verts, dup, newell_sq, area2, min_edge, alt, min_sin);
	if (dup || area2 <= static_cast<freal>(1e-7) || min_edge < p_min_edge_len ||
			alt < p_min_altitude || min_sin <= p_min_sin_angle) {
		return false;
	}
	return _is_poly_coplanar_y(p_poly, p_verts, p_max_y_deviation);
}

bool PostProcess::_diagonal_preserves_quality_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts,
		u32 p_i, u32 p_j, freal p_min_edge_len, freal p_min_altitude, freal p_min_sin_angle) const {
	const u32 lo = MIN(p_i, p_j);
	const u32 hi = MAX(p_i, p_j);
	Vector<Baker::NavPolyVert> sub1, sub2;
	_split_poly_diagonal(p_poly, lo, hi, sub1, sub2);

	bool dup = false;
	freal n1 = 0, a1 = 0, e1 = 0, alt1 = 0, s1 = 0;
	freal n2 = 0, a2 = 0, e2 = 0, alt2 = 0, s2 = 0;
	_calc_poly_metrics_xz(sub1, p_verts, dup, n1, a1, e1, alt1, s1);
	if (dup || a1 <= static_cast<freal>(1e-7) || e1 < p_min_edge_len || alt1 < p_min_altitude || s1 <= p_min_sin_angle) {
		return false;
	}
	_calc_poly_metrics_xz(sub2, p_verts, dup, n2, a2, e2, alt2, s2);
	if (dup || a2 <= static_cast<freal>(1e-7) || e2 < p_min_edge_len || alt2 < p_min_altitude || s2 <= p_min_sin_angle) {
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

void PostProcess::mark_jump_up_edges(Baker::NavMeshData &r_mesh,
		freal p_max_jump_height,
		freal p_min_jump_height,
		freal p_max_xz_dist,
		freal p_split_margin,
		freal p_voxel_cell_size,
		u32 p_max_verts_per_poly) const {
	if (r_mesh.polys.is_empty() || r_mesh.vertices.is_empty()) {
		return;
	}

	// 1. Build directed edge set and clear any flags on internal / tile-seam edges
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
		FPoint3 a;
		FPoint3 b;
		freal tx = 0, tz = 0; // Unit tangent A -> B in XZ
		freal nx = 0, nz = 0; // Unit outward normal in XZ (CW poly => (dz, -dx))
		freal len = 0;
		bool is_jump_down = false;
	};

	Vector<BoundaryEdge> boundary_edges;
	Vector<u32> jump_down_indices;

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

			const FPoint3 &A = r_mesh.vertices[u];
			const FPoint3 &B = r_mesh.vertices[v];
			const freal dx = B.x - A.x;
			const freal dz = B.z - A.z;
			const freal len = std::sqrt(dx * dx + dz * dz);
			if (len <= static_cast<freal>(1e-6)) {
				continue;
			}

			BoundaryEdge be;
			be.poly_idx = p;
			be.edge_idx = k;
			be.a = A;
			be.b = B;
			be.tx = dx / len;
			be.tz = dz / len;
			be.nx = dz / len;
			be.nz = -dx / len;
			be.len = len;
			be.is_jump_down = (r_mesh.poly_verts[idx_pos].edge_flags & Baker::EDGE_JUMP_DOWN) != 0;

			const u32 be_idx = boundary_edges.size();
			boundary_edges.push_back(be);
			if (be.is_jump_down) {
				jump_down_indices.push_back(be_idx);
			}
		}
	}

	if (jump_down_indices.is_empty()) {
		return;
	}

	// Copy polys into editable vectors so partial boundary overlaps can split cleanly
	Vector<Vector<Baker::NavPolyVert>> polys;
	_unpack_polys(r_mesh, polys);

	// Track which boundary_edges belong to each polygon so splits keep remaining (poly_idx, edge_idx) valid
	Vector<Vector<u32>> poly_bes;
	poly_bes.resize(polys.size());
	for (u32 bi = 0; bi < boundary_edges.size(); ++bi) {
		poly_bes[boundary_edges[bi].poly_idx].push_back(bi);
	}

	// Splits edge `edge_k` of `polys[p_idx]` at `t` in (0, 1).
	// `polys[p_idx]` keeps the prefix [0..t] (its edge moves to `polys[p_idx].size() - 2`).
	// A new polygon is appended holding the suffix [t..1] at edge index `0`.
	auto split_poly_edge = [&](u32 p_idx, u32 edge_k, freal t, u32 &out_prefix_edge_k, u32 &out_suffix_poly) {
		const Vector<Baker::NavPolyVert> &poly = polys[p_idx];
		const u32 m = poly.size();
		const u32 k_next = (edge_k + 1) % m;
		const u32 u = poly[edge_k].vert;
		const u32 v = poly[k_next].vert;
		const u8 orig_flag = poly[edge_k].edge_flags;

		const FPoint3 &A = r_mesh.vertices[u];
		const FPoint3 &B = r_mesh.vertices[v];
		const u32 mid_idx = r_mesh.vertices.size();
		r_mesh.vertices.push_back(FPoint3{
				A.x + t * (B.x - A.x),
				A.y + t * (B.y - A.y),
				A.z + t * (B.z - A.z) });

		// Pick the opposite vertex that yields the highest worst-case min_sin across both halves
		u32 best_opp = (edge_k + (m + 1) / 2) % m;
		freal best_min_sin = static_cast<freal>(-2.0);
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
			cand_prefix.push_back({ u, orig_flag }); // prefix edge (u -> mid_idx)
			cand_prefix.push_back({ mid_idx, Baker::EDGE_NONE }); // internal chord (mid_idx -> cand)

			Vector<Baker::NavPolyVert> cand_suffix;
			cand_suffix.push_back({ mid_idx, orig_flag }); // suffix edge (mid_idx -> v)
			cur = k_next;
			while (cur != cand) {
				cand_suffix.push_back(poly[cur]);
				cur = (cur + 1) % m;
			}
			cand_suffix.push_back({ poly[cand].vert, Baker::EDGE_NONE }); // internal chord (cand -> mid_idx)

			bool d1 = false, d2 = false;
			freal n1 = 0, a1 = 0, e1 = 0, alt1 = 0, s1 = 0;
			freal n2 = 0, a2 = 0, e2 = 0, alt2 = 0, s2 = 0;
			_calc_poly_metrics_xz(cand_prefix, r_mesh.vertices, d1, n1, a1, e1, alt1, s1);
			_calc_poly_metrics_xz(cand_suffix, r_mesh.vertices, d2, n2, a2, e2, alt2, s2);
			if (d1 || d2 || a1 <= static_cast<freal>(1e-7) || a2 <= static_cast<freal>(1e-7)) {
				continue;
			}

			const freal worst_sin = MIN(s1, s2);
			if (worst_sin > best_min_sin) {
				best_min_sin = worst_sin;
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

		// Remap any remaining boundary edges on p_idx to their new (poly_idx, edge_idx)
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
		freal s0 = 0;
		freal s1 = 0;
		bool operator<(const Interval &o) const {
			return s0 < o.s0;
		}
	};

	const freal min_back_dist = -p_voxel_cell_size;
	const freal min_jump_edge_len = MAX(p_voxel_cell_size, static_cast<freal>(0.05));
	Vector<Interval> intervals;

	for (u32 bi = 0; bi < boundary_edges.size(); ++bi) {
		const BoundaryEdge &L = boundary_edges[bi];
		intervals.clear();

		for (u32 ji = 0; ji < jump_down_indices.size(); ++ji) {
			const u32 uj = jump_down_indices[ji];
			if (uj == bi) {
				continue;
			}
			const BoundaryEdge &U = boundary_edges[uj];

			// 1. Facing check: outward normals point roughly opposite
			if ((L.nx * U.nx + L.nz * U.nz) >= static_cast<freal>(-0.3)) {
				continue;
			}

			// 2. Clip U (C -> D) to the signed-distance band [min_back_dist, p_max_xz_dist] in front of L
			const freal dC = (U.a.x - L.a.x) * L.nx + (U.a.z - L.a.z) * L.nz;
			const freal dD = (U.b.x - L.a.x) * L.nx + (U.b.z - L.a.z) * L.nz;
			freal t0 = 0, t1 = 1;

			auto clip_band = [&](freal d0, freal d1, freal bound, bool keep_less) -> bool {
				const bool in0 = keep_less ? (d0 <= bound) : (d0 >= bound);
				const bool in1 = keep_less ? (d1 <= bound) : (d1 >= bound);
				if (!in0 && !in1) {
					return false;
				}
				if (in0 != in1) {
					const freal t = (bound - d0) / (d1 - d0);
					if (in0) {
						t1 = MIN(t1, t);
					} else {
						t0 = MAX(t0, t);
					}
				}
				return t0 <= t1;
			};

			if (!clip_band(dC, dD, p_max_xz_dist, true) || !clip_band(dC, dD, min_back_dist, false)) {
				continue;
			}

			// 3. Project clipped U segment onto L's tangent [0, 1]
			const FPoint3 C_clip{
				U.a.x + t0 * (U.b.x - U.a.x),
				U.a.y + t0 * (U.b.y - U.a.y),
				U.a.z + t0 * (U.b.z - U.a.z)
			};
			const FPoint3 D_clip{
				U.a.x + t1 * (U.b.x - U.a.x),
				U.a.y + t1 * (U.b.y - U.a.y),
				U.a.z + t1 * (U.b.z - U.a.z)
			};

			const freal sC = ((C_clip.x - L.a.x) * L.tx + (C_clip.z - L.a.z) * L.tz) / L.len;
			const freal sD = ((D_clip.x - L.a.x) * L.tx + (D_clip.z - L.a.z) * L.tz) / L.len;
			const freal s0 = MAX(static_cast<freal>(0), MIN(sC, sD));
			const freal s1 = MIN(static_cast<freal>(1), MAX(sC, sD));
			if ((s1 - s0) * L.len < min_jump_edge_len) {
				continue;
			}

			// 4. Height check at the overlapping midpoint
			const freal s_mid = static_cast<freal>(0.5) * (s0 + s1);
			const freal yL = L.a.y + s_mid * (L.b.y - L.a.y);
			const freal yU = static_cast<freal>(0.5) * (C_clip.y + D_clip.y);
			const freal dy = yU - yL;
			if (dy <= p_min_jump_height || dy > p_max_jump_height) {
				continue;
			}

			intervals.push_back({ s0, s1 });
		}

		if (intervals.is_empty()) {
			continue;
		}

		// Merge overlapping/adjacent intervals on L
		intervals.sort();
		const freal merge_gap_s = p_split_margin / L.len;
		Vector<Interval> merged;
		merged.push_back(intervals[0]);
		for (u32 i = 1; i < intervals.size(); ++i) {
			Interval &back = merged[merged.size() - 1];
			if (intervals[i].s0 <= back.s1 + merge_gap_s) {
				back.s1 = MAX(back.s1, intervals[i].s1);
			} else {
				merged.push_back(intervals[i]);
			}
		}

		// Apply splits from highest s1 down to lowest s0 so prefix tracking stays exact
		u32 cur_poly = L.poly_idx;
		u32 cur_edge = L.edge_idx;
		freal scale = 1.0;

		for (u32 mi = merged.size(); mi > 0; --mi) {
			freal s0 = merged[mi - 1].s0;
			freal s1 = merged[mi - 1].s1;

			if (s0 <= merge_gap_s) {
				s0 = 0;
			}
			if (s1 >= scale - merge_gap_s) {
				s1 = scale;
			}
			if ((s1 - s0) * L.len < min_jump_edge_len) {
				continue;
			}

			u32 jump_poly = cur_poly;
			u32 jump_edge = cur_edge;

			if (s1 < scale) {
				const freal t1 = s1 / scale;
				u32 dummy_suffix = 0;
				split_poly_edge(cur_poly, cur_edge, t1, cur_edge, dummy_suffix);
				scale = s1;
				jump_poly = cur_poly;
				jump_edge = cur_edge;
			}

			if (s0 > static_cast<freal>(0)) {
				const freal t0 = s0 / scale;
				u32 suffix_poly = 0;
				split_poly_edge(cur_poly, cur_edge, t0, cur_edge, suffix_poly);
				scale = s0;
				jump_poly = suffix_poly;
				jump_edge = 0;
			}

			polys[jump_poly][jump_edge].edge_flags |= Baker::EDGE_JUMP_UP;
		}
	}

	_pack_polys(polys, r_mesh);

	enforce_strict_convexity(r_mesh);
	if (p_max_verts_per_poly >= 3) {
		cap_poly_vertices(r_mesh, p_max_verts_per_poly);
	}
	clean_small_polys(r_mesh, p_max_verts_per_poly);
	if (p_max_verts_per_poly >= 3) {
		cap_poly_vertices(r_mesh, p_max_verts_per_poly);
	}
}

void PostProcess::clean_small_polys(Baker::NavMeshData &r_mesh, u32 p_max_verts_per_poly,
		freal p_min_normal_len_sq, freal p_max_y_deviation, freal p_min_sin_angle,
		freal p_min_edge_len, freal p_min_altitude) const {
	if (r_mesh.polys.is_empty() || r_mesh.vertices.is_empty()) {
		return;
	}

	auto needs_cleanup = [&](const Vector<Baker::NavPolyVert> &poly) -> bool {
		bool dup = false;
		freal newell_sq = 0, area2 = 0, min_edge = 0, alt = 0, min_sin = 0;
		_calc_poly_metrics_xz(poly, r_mesh.vertices, dup, newell_sq, area2, min_edge, alt, min_sin);
		return dup || newell_sq <= p_min_normal_len_sq || area2 <= static_cast<freal>(1e-7) ||
				min_edge < p_min_edge_len || alt < p_min_altitude || min_sin <= p_min_sin_angle;
	};

	Vector<Vector<Baker::NavPolyVert>> polys;
	_unpack_polys(r_mesh, polys);

	const freal pass_y_devs[2] = {
		p_max_y_deviation,
		MAX(p_max_y_deviation * static_cast<freal>(2.0), static_cast<freal>(0.05))
	};
	const u32 num_passes = (pass_y_devs[1] > pass_y_devs[0]) ? 2 : 1;
	const freal max_collapse_len = MAX(p_min_edge_len * static_cast<freal>(5.0), static_cast<freal>(0.01));
	const freal max_collapse_len_sq = max_collapse_len * max_collapse_len;

	for (u32 pass = 0; pass < num_passes; ++pass) {
		const freal curr_y_dev = pass_y_devs[pass];
		bool changed = true;

		while (changed) {
			changed = false;

			for (u32 i = 0; i < polys.size(); ++i) {
				if (!needs_cleanup(polys[i])) {
					continue;
				}
				const Vector<Baker::NavPolyVert> &pa = polys[i];

				// 1. Direct convex merge into an adjacent neighbor (0 gaps)
				freal best_len_sq = -1.0;
				u32 best_j = UINT32_MAX;
				u32 best_ea = 0, best_eb = 0;

				for (u32 j = 0; j < polys.size(); ++j) {
					if (j == i) {
						continue;
					}
					const Vector<Baker::NavPolyVert> &pb = polys[j];
					if (pa.size() + pb.size() - 2 > p_max_verts_per_poly) {
						continue;
					}

					for (u32 ea = 0; ea < pa.size(); ++ea) {
						const u32 u = pa[ea].vert;
						const u32 v = pa[(ea + 1) % pa.size()].vert;
						for (u32 eb = 0; eb < pb.size(); ++eb) {
							if (pb[eb].vert == v && pb[(eb + 1) % pb.size()].vert == u) {
								const FPoint3 &pu = r_mesh.vertices[u];
								const FPoint3 &pv = r_mesh.vertices[v];
								const freal len_sq = (pv.x - pu.x) * (pv.x - pu.x) + (pv.z - pu.z) * (pv.z - pu.z);
								if (len_sq > best_len_sq) {
									Vector<Baker::NavPolyVert> merged;
									for (u32 k = 1; k < pa.size(); ++k) {
										merged.push_back(pa[(ea + k) % pa.size()]);
									}
									for (u32 k = 1; k < pb.size(); ++k) {
										merged.push_back(pb[(eb + k) % pb.size()]);
									}
									if (_is_poly_valid_strict(merged, r_mesh.vertices, curr_y_dev,
												p_min_edge_len, p_min_altitude, p_min_sin_angle)) {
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

				if (best_j != UINT32_MAX) {
					const Vector<Baker::NavPolyVert> &pb = polys[best_j];
					Vector<Baker::NavPolyVert> merged;
					for (u32 k = 1; k < pa.size(); ++k) {
						merged.push_back(pa[(best_ea + k) % pa.size()]);
					}
					for (u32 k = 1; k < pb.size(); ++k) {
						merged.push_back(pb[(best_eb + k) % pb.size()]);
					}
					polys[i] = merged;
					polys.remove(best_j);
					changed = true;
					break;
				}

				// 2. 2-to-2 Edge Flip with an adjacent triangle (0 gaps; fixes obtuse slivers)
				if (pa.size() == 3) {
					bool flipped = false;
					for (u32 ea = 0; ea < 3 && !flipped; ++ea) {
						const u32 u = pa[ea].vert;
						const u32 v = pa[(ea + 1) % 3].vert;
						const u32 a = pa[(ea + 2) % 3].vert;
						const u8 flag_au = pa[(ea + 2) % 3].edge_flags;
						const u8 flag_va = pa[(ea + 1) % 3].edge_flags;

						for (u32 j = 0; j < polys.size(); ++j) {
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

								Vector<Baker::NavPolyVert> new_a, new_b, quad;
								new_a.push_back({ a, flag_au });
								new_a.push_back({ u, flag_ud });
								new_a.push_back({ d, Baker::EDGE_NONE });

								new_b.push_back({ d, flag_dv });
								new_b.push_back({ v, flag_va });
								new_b.push_back({ a, Baker::EDGE_NONE });

								quad.push_back({ a, 0 });
								quad.push_back({ u, 0 });
								quad.push_back({ d, 0 });
								quad.push_back({ v, 0 });

								if (_is_poly_coplanar_y(quad, r_mesh.vertices, curr_y_dev) &&
										_is_poly_valid_strict(new_a, r_mesh.vertices, curr_y_dev, p_min_edge_len, p_min_altitude, p_min_sin_angle) &&
										_is_poly_valid_strict(new_b, r_mesh.vertices, curr_y_dev, p_min_edge_len, p_min_altitude, p_min_sin_angle)) {
									polys[i] = new_a;
									polys[j] = new_b;
									flipped = true;
									changed = true;
									break;
								}
							}
							if (flipped) {
								break;
							}
						}
					}
					if (changed) {
						break;
					}
				}

				// 3. Constrained Short-Edge Collapse (0 gaps; fixes T-junction / split slivers)
				bool collapsed = false;
				for (u32 ea = 0; ea < pa.size() && !collapsed; ++ea) {
					const u32 u = pa[ea].vert;
					const u32 v = pa[(ea + 1) % pa.size()].vert;
					const FPoint3 &pu = r_mesh.vertices[u];
					const FPoint3 &pv = r_mesh.vertices[v];
					const freal dx = pv.x - pu.x, dz = pv.z - pu.z;
					if (dx * dx + dz * dz > max_collapse_len_sq) {
						continue;
					}
					if (std::abs(pv.y - pu.y) > curr_y_dev) {
						continue;
					}

					const u32 dirs[2][2] = { { v, u }, { u, v } };
					for (u32 dir = 0; dir < 2 && !collapsed; ++dir) {
						const u32 v_drop = dirs[dir][0];
						const u32 v_keep = dirs[dir][1];

						bool ok = true;
						Vector<u32> affected_indices;
						Vector<Vector<Baker::NavPolyVert>> affected_sims;

						for (u32 p_idx = 0; p_idx < polys.size(); ++p_idx) {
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
										p_min_edge_len, p_min_altitude, p_min_sin_angle);
								const bool sim_valid = _is_poly_valid_strict(sim, r_mesh.vertices, curr_y_dev,
										p_min_edge_len, p_min_altitude, p_min_sin_angle);
								if (orig_valid && !sim_valid) {
									ok = false;
									break;
								}
								if (!sim_valid) {
									bool d1 = false, d2 = false;
									freal n1 = 0, a1 = 0, e1 = 0, alt1 = 0, s1 = 0;
									freal n2 = 0, a2 = 0, e2 = 0, alt2 = 0, s2 = 0;
									_calc_poly_metrics_xz(orig, r_mesh.vertices, d1, n1, a1, e1, alt1, s1);
									_calc_poly_metrics_xz(sim, r_mesh.vertices, d2, n2, a2, e2, alt2, s2);
									if (d2 || a2 <= static_cast<freal>(1e-7) ||
											!_is_poly_coplanar_y(sim, r_mesh.vertices, curr_y_dev) ||
											s2 <= s1) {
										ok = false;
										break;
									}
								}
							}

							affected_indices.push_back(p_idx);
							affected_sims.push_back(sim);
						}

						if (ok && !affected_indices.is_empty()) {
							for (u32 ai = affected_indices.size(); ai > 0; --ai) {
								const u32 p_idx = affected_indices[ai - 1];
								if (affected_sims[ai - 1].size() < 3) {
									polys.remove(p_idx);
								} else {
									polys[p_idx] = affected_sims[ai - 1];
								}
							}
							collapsed = true;
							changed = true;
						}
					}
				}

				if (changed) {
					break;
				}
			}
		}
	}

	_pack_polys(polys, r_mesh);
}

void PostProcess::enforce_strict_convexity(Baker::NavMeshData &r_mesh, freal p_min_sin_angle,
		freal p_min_edge_len, freal p_min_altitude) const {
	if (r_mesh.polys.is_empty() || r_mesh.vertices.is_empty()) {
		return;
	}

	Vector<Baker::NavPolyVert> new_poly_verts;
	Vector<Baker::NavPoly> new_polys;
	Vector<Vector<Baker::NavPolyVert>> pending;
	Vector<bool> is_bad;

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

			freal area2 = 0;
			for (u32 k = 0; k < m; ++k) {
				const FPoint3 &a = r_mesh.vertices[curr[k].vert];
				const FPoint3 &b = r_mesh.vertices[curr[(k + 1) % m].vert];
				area2 += (a.x * b.z - b.x * a.z);
			}
			if (std::abs(area2) <= static_cast<freal>(1e-8)) {
				continue;
			}

			if (m == 3) {
				_emit_poly(curr, new_poly_verts, new_polys);
				continue;
			}

			const freal sign = (area2 > 0) ? static_cast<freal>(1.0) : static_cast<freal>(-1.0);

			// Flag vertices that are collinear or reflex in XZ
			is_bad.resize(m);
			bool any_bad = false;
			for (u32 i = 0; i < m; ++i) {
				const FPoint3 &a = r_mesh.vertices[curr[(i + m - 1) % m].vert];
				const FPoint3 &b = r_mesh.vertices[curr[i].vert];
				const FPoint3 &c = r_mesh.vertices[curr[(i + 1) % m].vert];

				const freal abx = b.x - a.x;
				const freal abz = b.z - a.z;
				const freal bcx = c.x - b.x;
				const freal bcz = c.z - b.z;
				const freal len_ab = std::sqrt(abx * abx + abz * abz);
				const freal len_bc = std::sqrt(bcx * bcx + bcz * bcz);

				bool bad = false;
				if (len_ab <= static_cast<freal>(1e-6) || len_bc <= static_cast<freal>(1e-6)) {
					bad = true;
				} else {
					const freal sin_turn = ((abx * bcz - abz * bcx) * sign) / (len_ab * len_bc);
					if (sin_turn <= p_min_sin_angle) {
						bad = true;
					}
				}

				is_bad[i] = bad;
				if (bad) {
					any_bad = true;
				}
			}

			if (!any_bad) {
				_emit_poly(curr, new_poly_verts, new_polys);
				continue;
			}

			// Find best valid split diagonal starting at a bad vertex.
			// Tier 1: preserves quality metrics on both halves; prefer fixing two bad verts at once, then shortest diagonal.
			u32 best_i = UINT32_MAX;
			u32 best_j = UINT32_MAX;
			bool best_tier1 = false;
			bool best_both_bad = false;
			freal best_len_sq = FLT_MAX;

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
							p_min_edge_len, p_min_altitude, p_min_sin_angle);
					if (best_tier1 && !tier1) {
						continue;
					}

					const bool both_bad = is_bad[j];
					if (tier1 == best_tier1 && best_both_bad && !both_bad) {
						continue;
					}

					const FPoint3 &a = r_mesh.vertices[curr[i].vert];
					const FPoint3 &b = r_mesh.vertices[curr[j].vert];
					const freal dx = b.x - a.x;
					const freal dz = b.z - a.z;
					const freal len_sq = dx * dx + dz * dz;

					if (tier1 == best_tier1 && both_bad == best_both_bad && len_sq >= best_len_sq) {
						continue;
					}

					if (_is_diagonal_valid_xz(curr, r_mesh.vertices, sign, i, j)) {
						best_i = i;
						best_j = j;
						best_tier1 = tier1;
						best_both_bad = both_bad;
						best_len_sq = len_sq;
					}
				}
			}

			if (best_i == UINT32_MAX) {
				// No valid internal diagonal (only possible on near-degenerate slivers); emit as-is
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

u64 PostProcess::_make_edge_key(u32 p_a, u32 p_b) const {
	return (static_cast<u64>(p_a) << 32) | static_cast<u64>(p_b);
}

freal PostProcess::_cross_xz(const FPoint3 &p_a, const FPoint3 &p_b, const FPoint3 &p_c) const {
	return (p_b.x - p_a.x) * (p_c.z - p_a.z) - (p_b.z - p_a.z) * (p_c.x - p_a.x);
}

bool PostProcess::_segments_intersect_xz(const FPoint3 &p_a, const FPoint3 &p_b, const FPoint3 &p_c, const FPoint3 &p_d) const {
	const freal eps = static_cast<freal>(1e-6);
	if (MAX(p_a.x, p_b.x) < MIN(p_c.x, p_d.x) - eps || MIN(p_a.x, p_b.x) > MAX(p_c.x, p_d.x) + eps ||
			MAX(p_a.z, p_b.z) < MIN(p_c.z, p_d.z) - eps || MIN(p_a.z, p_b.z) > MAX(p_c.z, p_d.z) + eps) {
		return false;
	}

	const freal d1 = _cross_xz(p_a, p_b, p_c);
	const freal d2 = _cross_xz(p_a, p_b, p_d);
	const freal d3 = _cross_xz(p_c, p_d, p_a);
	const freal d4 = _cross_xz(p_c, p_d, p_b);

	const bool straddle_ab = (d1 >= 0 && d2 <= 0) || (d1 <= 0 && d2 >= 0);
	const bool straddle_cd = (d3 >= 0 && d4 <= 0) || (d3 <= 0 && d4 >= 0);
	return straddle_ab && straddle_cd;
}

bool PostProcess::_in_cone_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts, freal p_sign, u32 p_i, u32 p_j) const {
	const u32 m = p_poly.size();
	const FPoint3 &prev = p_verts[p_poly[(p_i + m - 1) % m].vert];
	const FPoint3 &curr = p_verts[p_poly[p_i].vert];
	const FPoint3 &next = p_verts[p_poly[(p_i + 1) % m].vert];
	const FPoint3 &target = p_verts[p_poly[p_j].vert];

	const freal eps = static_cast<freal>(1e-8);

	// Convex or 180-deg collinear vertex
	if (_cross_xz(prev, curr, next) * p_sign >= -eps) {
		return (_cross_xz(curr, next, target) * p_sign > eps) &&
				(_cross_xz(prev, curr, target) * p_sign > eps);
	}

	// Reflex (concave) vertex
	return !((_cross_xz(curr, prev, target) * p_sign >= -eps) &&
			(_cross_xz(next, curr, target) * p_sign >= -eps));
}

freal PostProcess::_subpoly_area2_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts, u32 p_start_idx, u32 p_end_idx) const {
	const u32 m = p_poly.size();
	freal area2 = 0;
	u32 curr = p_start_idx;
	while (curr != p_end_idx) {
		const u32 next = (curr + 1) % m;
		const FPoint3 &a = p_verts[p_poly[curr].vert];
		const FPoint3 &b = p_verts[p_poly[next].vert];
		area2 += (a.x * b.z - b.x * a.z);
		curr = next;
	}
	const FPoint3 &a = p_verts[p_poly[p_end_idx].vert];
	const FPoint3 &b = p_verts[p_poly[p_start_idx].vert];
	area2 += (a.x * b.z - b.x * a.z);
	return area2;
}

bool PostProcess::_is_diagonal_valid_xz(const Vector<Baker::NavPolyVert> &p_poly, const Vector<FPoint3> &p_verts, freal p_sign, u32 p_i, u32 p_j) const {
	const u32 m = p_poly.size();

	// 1. Diagonal must enter the interior at both endpoints
	if (!_in_cone_xz(p_poly, p_verts, p_sign, p_i, p_j) || !_in_cone_xz(p_poly, p_verts, p_sign, p_j, p_i)) {
		return false;
	}

	// 2. Both resulting sub-polygons must have non-degenerate area (prevents collinear slivers)
	const freal min_area2 = static_cast<freal>(1e-7);
	if (_subpoly_area2_xz(p_poly, p_verts, p_i, p_j) * p_sign <= min_area2 ||
			_subpoly_area2_xz(p_poly, p_verts, p_j, p_i) * p_sign <= min_area2) {
		return false;
	}

	// 3. Diagonal must not cross or touch any non-adjacent polygon edge
	const FPoint3 &a = p_verts[p_poly[p_i].vert];
	const FPoint3 &b = p_verts[p_poly[p_j].vert];
	for (u32 k = 0; k < m; ++k) {
		const u32 k_next = (k + 1) % m;
		if (k == p_i || k_next == p_i || k == p_j || k_next == p_j) {
			continue;
		}
		if (_segments_intersect_xz(a, b, p_verts[p_poly[k].vert], p_verts[p_poly[k_next].vert])) {
			return false;
		}
	}

	return true;
}

void PostProcess::remove_t_junctions(Baker::NavMeshData &r_mesh, freal p_xz_eps, freal p_y_eps) const {
	if (r_mesh.polys.is_empty() || r_mesh.vertices.is_empty()) {
		return;
	}

	// 1. Collect all directed edges across the entire mesh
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

	// 2. Collect unique vertices belonging to unmatched edges (outer borders & T-junction seams)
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

	const freal xz_eps_sq = p_xz_eps * p_xz_eps;
	Vector<SplitVert> splits;
	Vector<Baker::NavPolyVert> new_poly_verts;

	// 3. Rebuild flat poly_verts buffer while inserting collinear T-junction vertices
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

			// Skip edges that already have an exact twin (v -> u)
			if (has_twin) {
				continue;
			}

			const FPoint3 &A = r_mesh.vertices[u];
			const FPoint3 &B = r_mesh.vertices[v];
			const freal dx = B.x - A.x;
			const freal dz = B.z - A.z;
			const freal len_sq = dx * dx + dz * dz;
			if (len_sq <= static_cast<freal>(1e-10)) {
				continue;
			}

			const freal min_x = MIN(A.x, B.x) - p_xz_eps;
			const freal max_x = MAX(A.x, B.x) + p_xz_eps;
			const freal min_z = MIN(A.z, B.z) - p_xz_eps;
			const freal max_z = MAX(A.z, B.z) + p_xz_eps;

			u32 lo = 0;
			u32 hi = open_verts.size();
			while (lo < hi) {
				const u32 mid = lo + (hi - lo) / 2;
				if (open_verts[mid].x < min_x) {
					lo = mid + 1;
				} else {
					hi = mid;
				}
			}

			splits.clear();
			for (u32 ov_i = lo; ov_i < open_verts.size(); ++ov_i) {
				const OpenVert &ov = open_verts[ov_i];
				if (ov.x > max_x) {
					break;
				}
				const u32 c_idx = ov.v_idx;
				if (c_idx == u || c_idx == v) {
					continue;
				}

				const FPoint3 &P = r_mesh.vertices[c_idx];
				if (P.z < min_z || P.z > max_z) {
					continue;
				}

				const freal da_sq = (P.x - A.x) * (P.x - A.x) + (P.z - A.z) * (P.z - A.z);
				const freal db_sq = (P.x - B.x) * (P.x - B.x) + (P.z - B.z) * (P.z - B.z);
				if (da_sq <= xz_eps_sq || db_sq <= xz_eps_sq) {
					continue;
				}

				const freal t = ((P.x - A.x) * dx + (P.z - A.z) * dz) / len_sq;
				if (t <= 0 || t >= 1) {
					continue;
				}

				const freal proj_x = A.x + t * dx;
				const freal proj_z = A.z + t * dz;
				const freal perp_sq = (P.x - proj_x) * (P.x - proj_x) + (P.z - proj_z) * (P.z - proj_z);
				if (perp_sq > xz_eps_sq) {
					continue;
				}

				const freal proj_y = A.y + t * (B.y - A.y);
				if (std::abs(P.y - proj_y) > p_y_eps) {
					continue;
				}

				splits.push_back({ c_idx, t });
			}

			if (!splits.is_empty()) {
				splits.sort();
				for (u32 s = 0; s < splits.size(); ++s) {
					new_poly_verts.push_back({ splits[s].v_idx, eflag });
				}
			}
		}

		poly.first_index = new_first;
		poly.num_indices = new_poly_verts.size() - new_first;
	}

	r_mesh.poly_verts = new_poly_verts;
}

void PostProcess::cap_poly_vertices(Baker::NavMeshData &r_mesh, u32 p_max_verts_per_poly,
		freal p_min_sin_angle, freal p_min_edge_len, freal p_min_altitude) const {
	if (r_mesh.polys.is_empty() || r_mesh.vertices.is_empty()) {
		return;
	}

	const u32 max_verts = MAX(static_cast<u32>(3), p_max_verts_per_poly);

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

			freal area2 = 0;
			for (u32 k = 0; k < m; ++k) {
				const FPoint3 &a = r_mesh.vertices[curr[k].vert];
				const FPoint3 &b = r_mesh.vertices[curr[(k + 1) % m].vert];
				area2 += (a.x * b.z - b.x * a.z);
			}
			if (std::abs(area2) <= static_cast<freal>(1e-8)) {
				continue;
			}
			const freal sign = (area2 > 0) ? static_cast<freal>(1.0) : static_cast<freal>(-1.0);

			u32 best_i = UINT32_MAX;
			u32 best_j = UINT32_MAX;
			bool best_tier1 = false;
			u32 best_imbalance = UINT32_MAX;
			freal best_len_sq = FLT_MAX;

			for (u32 i = 0; i < m; ++i) {
				for (u32 j = i + 2; j < m; ++j) {
					if (i == 0 && j == m - 1) {
						continue;
					}

					const bool tier1 = _diagonal_preserves_quality_xz(curr, r_mesh.vertices, i, j,
							p_min_edge_len, p_min_altitude, p_min_sin_angle);
					if (best_tier1 && !tier1) {
						continue;
					}

					const u32 sub1_count = (j - i) + 1;
					const u32 sub2_count = (m - (j - i)) + 1;
					const u32 imbalance = (sub1_count > sub2_count) ? (sub1_count - sub2_count) : (sub2_count - sub1_count);

					if (tier1 == best_tier1 && imbalance > best_imbalance) {
						continue;
					}

					const FPoint3 &a = r_mesh.vertices[curr[i].vert];
					const FPoint3 &b = r_mesh.vertices[curr[j].vert];
					const freal dx = b.x - a.x;
					const freal dz = b.z - a.z;
					const freal len_sq = dx * dx + dz * dz;

					if (tier1 == best_tier1 && imbalance == best_imbalance && len_sq >= best_len_sq) {
						continue;
					}

					if (_is_diagonal_valid_xz(curr, r_mesh.vertices, sign, i, j)) {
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
