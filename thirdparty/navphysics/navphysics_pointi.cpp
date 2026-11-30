// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#include "navphysics_pointi.h"
#include <cmath>

namespace NavPhysics {

void IPoint2::slide_velocity_on_wall_vec(const IPoint2 &p_wall_vec) {
	// The dot contains the polarity (relative to the wall) and the magnitude of the slide.
	freal dot = p_wall_vec.dot_normalized(*this);
	freal vel_mag = lengthf();
	*this = p_wall_vec;
	normalize_to_scale(vel_mag * dot);
}

void IPoint2::slide_velocity_on_wall(const IPoint2 &p_wall_a, const IPoint2 &p_wall_b) {
	IPoint2 wall_vec = p_wall_b - p_wall_a;
	slide_velocity_on_wall_vec(wall_vec);
}

bool IPoint3::segments_intersect_xz(const IPoint3 &p_a, const IPoint3 &p_b, const IPoint3 &p_c, const IPoint3 &p_d) {
	if (MAX(p_a.x, p_b.x) < MIN(p_c.x, p_d.x) || MIN(p_a.x, p_b.x) > MAX(p_c.x, p_d.x) ||
			MAX(p_a.z, p_b.z) < MIN(p_c.z, p_d.z) || MIN(p_a.z, p_b.z) > MAX(p_c.z, p_d.z)) {
		return false;
	}

	const i64 d1 = cross_xz(p_a, p_b, p_c);
	const i64 d2 = cross_xz(p_a, p_b, p_d);
	const i64 d3 = cross_xz(p_c, p_d, p_a);
	const i64 d4 = cross_xz(p_c, p_d, p_b);

	const bool straddle_ab = (d1 >= 0 && d2 <= 0) || (d1 <= 0 && d2 >= 0);
	const bool straddle_cd = (d3 >= 0 && d4 <= 0) || (d3 <= 0 && d4 >= 0);
	return straddle_ab && straddle_cd;
}

void IPoint3::quantize_from(const FPoint3 &p_world, const FPoint3 &p_origin, f64 p_scale) {
	x = static_cast<i32>(std::llround((static_cast<f64>(p_world.x) - static_cast<f64>(p_origin.x)) * p_scale));
	y = static_cast<i32>(std::llround((static_cast<f64>(p_world.y) - static_cast<f64>(p_origin.y)) * p_scale));
	z = static_cast<i32>(std::llround((static_cast<f64>(p_world.z) - static_cast<f64>(p_origin.z)) * p_scale));
}

FPoint3 IPoint3::dequantize_to(const FPoint3 &p_origin, f64 p_inv_scale) const {
	return FPoint3(
			static_cast<freal>(static_cast<f64>(p_origin.x) + static_cast<f64>(x) * p_inv_scale),
			static_cast<freal>(static_cast<f64>(p_origin.y) + static_cast<f64>(y) * p_inv_scale),
			static_cast<freal>(static_cast<f64>(p_origin.z) + static_cast<f64>(z) * p_inv_scale));
}

void PolyGeom::calc_poly_metrics_xz(const IPoint3 *p_verts, const u32 *p_poly_indices, u32 p_count, MetricsXZ &r_metrics) {
	r_metrics = MetricsXZ{};
	r_metrics.min_edge_sq = UINT64_MAX;

	if (p_count < 3) {
		r_metrics.min_edge_sq = 0;
		r_metrics.has_degenerate_edge = true;
		r_metrics.min_sin_cross = -1;
		return;
	}

	for (u32 i = 0; i < p_count && !r_metrics.dup_vert; ++i) {
		const u32 vi = p_poly_indices[i];
		for (u32 j = i + 1; j < p_count; ++j) {
			if (vi == p_poly_indices[j]) {
				r_metrics.dup_vert = true;
				break;
			}
		}
	}

	const IPoint3 &p0 = p_verts[p_poly_indices[0]];
	i64 newell_x = 0;
	i64 newell_y = 0;
	i64 newell_z = 0;

	for (u32 i = 0; i < p_count; ++i) {
		const IPoint3 &a = p_verts[p_poly_indices[i]];
		const IPoint3 &b = p_verts[p_poly_indices[(i + 1) % p_count]];
		r_metrics.area2 += static_cast<i64>(a.x) * b.z - static_cast<i64>(b.x) * a.z;

		const u64 len_sq = IPoint3::dist_sq_xz(a, b);
		if (len_sq < r_metrics.min_edge_sq) {
			r_metrics.min_edge_sq = len_sq;
		}
		if (len_sq > r_metrics.max_edge_sq) {
			r_metrics.max_edge_sq = len_sq;
		}

		// Shift relative to p0 so intermediate sums stay compact (closed-loop translation invariant).
		const i64 ax = static_cast<i64>(a.x) - p0.x;
		const i64 ay = static_cast<i64>(a.y) - p0.y;
		const i64 az = static_cast<i64>(a.z) - p0.z;
		const i64 bx = static_cast<i64>(b.x) - p0.x;
		const i64 by = static_cast<i64>(b.y) - p0.y;
		const i64 bz = static_cast<i64>(b.z) - p0.z;

		newell_x += (az + bz) * (by - ay);
		newell_y += (ax + bx) * (bz - az);
		newell_z += (ay + by) * (bx - ax);
	}

	const u64 nx_abs = Math::uabs64(newell_x);
	const u64 ny_abs = Math::uabs64(newell_y);
	const u64 nz_abs = Math::uabs64(newell_z);
	r_metrics.newell_len_sq =
			Math::U128::mul_u64(nx_abs, nx_abs) +
			Math::U128::mul_u64(ny_abs, ny_abs) +
			Math::U128::mul_u64(nz_abs, nz_abs);

	bool has_min = false;
	for (u32 i = 0; i < p_count; ++i) {
		const IPoint3 &a = p_verts[p_poly_indices[(i + p_count - 1) % p_count]];
		const IPoint3 &b = p_verts[p_poly_indices[i]];
		const IPoint3 &c = p_verts[p_poly_indices[(i + 1) % p_count]];

		const u64 lab_sq = IPoint3::dist_sq_xz(a, b);
		const u64 lbc_sq = IPoint3::dist_sq_xz(b, c);
		if (lab_sq == 0 || lbc_sq == 0) {
			r_metrics.has_degenerate_edge = true;
			r_metrics.min_sin_cross = -1;
			r_metrics.min_sin_len1_sq = 0;
			r_metrics.min_sin_len2_sq = 0;
			return;
		}

		const i64 cross = IPoint3::cross_xz(a, b, c);
		if (!has_min || Math::compare_sin_turn(cross, lab_sq, lbc_sq, r_metrics.min_sin_cross, r_metrics.min_sin_len1_sq, r_metrics.min_sin_len2_sq) < 0) {
			has_min = true;
			r_metrics.min_sin_cross = cross;
			r_metrics.min_sin_len1_sq = lab_sq;
			r_metrics.min_sin_len2_sq = lbc_sq;
		}
	}
}

bool PolyGeom::check_metrics_quality(const MetricsXZ &p_m, bool p_require_strict_convex,
		u64 p_min_edge_sq, u64 p_min_alt_sq,
		bool p_sin_thresh_neg, u32 p_min_sin_sq_q30,
		const Math::U128 &p_min_newell_sq) {
	if (p_m.dup_vert || p_m.has_degenerate_edge || p_m.area2 <= 0 ||
			p_m.min_edge_sq < p_min_edge_sq || p_m.max_edge_sq == 0) {
		return false;
	}

	if (p_min_alt_sq > 0) {
		const u64 a2 = static_cast<u64>(p_m.area2);
		const Math::U128 area2_sq = Math::U128::mul_u64(a2, a2);
		const Math::U128 req_sq = Math::U128::mul_u64(p_min_alt_sq, p_m.max_edge_sq);
		if (area2_sq < req_sq) {
			return false;
		}
	}

	const bool thresh_neg = p_require_strict_convex ? p_sin_thresh_neg : true;
	const u32 sin_sq = p_require_strict_convex ? p_min_sin_sq_q30 : 11U; // ~(-1e-4)^2 * 2^30
	if (!Math::sin_turn_greater_than(p_m.min_sin_cross, p_m.min_sin_len1_sq, p_m.min_sin_len2_sq,
				thresh_neg, sin_sq)) {
		return false;
	}

	if (!p_min_newell_sq.is_zero() && p_m.newell_len_sq <= p_min_newell_sq) {
		return false;
	}

	return true;
}

bool PolyGeom::is_poly_coplanar_y(const IPoint3 *p_verts, const u32 *p_poly_indices, u32 p_count, u64 p_max_y_deviation) {
	if (p_count <= 3) {
		return true;
	}

	const IPoint3 &p0 = p_verts[p_poly_indices[0]];
	i64 nx = 0;
	i64 ny = 0;
	i64 nz = 0;
	i64 sum_x = 0;
	i64 sum_y = 0;
	i64 sum_z = 0;

	for (u32 i = 0; i < p_count; ++i) {
		const IPoint3 &a = p_verts[p_poly_indices[i]];
		const IPoint3 &b = p_verts[p_poly_indices[(i + 1) % p_count]];

		const i64 ax = static_cast<i64>(a.x) - p0.x;
		const i64 ay = static_cast<i64>(a.y) - p0.y;
		const i64 az = static_cast<i64>(a.z) - p0.z;
		const i64 bx = static_cast<i64>(b.x) - p0.x;
		const i64 by = static_cast<i64>(b.y) - p0.y;
		const i64 bz = static_cast<i64>(b.z) - p0.z;

		sum_x += ax;
		sum_y += ay;
		sum_z += az;

		nx += (az + bz) * (by - ay);
		ny += (ax + bx) * (bz - az);
		nz += (ay + by) * (bx - ax);
	}

	const u64 nx_abs = Math::uabs64(nx);
	const u64 ny_abs = Math::uabs64(ny);
	const u64 nz_abs = Math::uabs64(nz);

	const Math::U128 ny_sq = Math::U128::mul_u64(ny_abs, ny_abs);
	const Math::U128 len_sq =
			Math::U128::mul_u64(nx_abs, nx_abs) +
			ny_sq +
			Math::U128::mul_u64(nz_abs, nz_abs);
	if (len_sq.is_zero()) {
		return false;
	}
	// Require |ny| > 1e-5 * |n| <=> ny^2 * 10^10 > len_sq.
	if (Math::mul_cmp_u128(ny_sq, Math::U128::from_u64(10000000000ULL), len_sq, Math::U128::from_u64(1)) <= 0) {
		return false;
	}

	const u64 max_dev_scaled = static_cast<u64>(p_count) * p_max_y_deviation;
	const Math::U128 max_dev_sq = Math::U128::mul_u64(max_dev_scaled, max_dev_scaled);

	for (u32 i = 0; i < p_count; ++i) {
		const IPoint3 &p = p_verts[p_poly_indices[i]];
		const i64 dx = static_cast<i64>(p_count) * (static_cast<i64>(p.x) - p0.x) - sum_x;
		const i64 dy = static_cast<i64>(p_count) * (static_cast<i64>(p.y) - p0.y) - sum_y;
		const i64 dz = static_cast<i64>(p_count) * (static_cast<i64>(p.z) - p0.z) - sum_z;

		const Math::U128 abs_nd = Math::abs_dot3_128(nx, ny, nz, dx, dy, dz);
		if (Math::mul_cmp_u128(abs_nd, abs_nd, max_dev_sq, len_sq) > 0) {
			return false;
		}
	}
	return true;
}

bool PolyGeom::in_cone_xz(const IPoint3 *p_verts, const u32 *p_poly_indices, u32 p_count, i64 p_sign, u32 p_i, u32 p_j) {
	const IPoint3 &prev = p_verts[p_poly_indices[(p_i + p_count - 1) % p_count]];
	const IPoint3 &curr = p_verts[p_poly_indices[p_i]];
	const IPoint3 &next = p_verts[p_poly_indices[(p_i + 1) % p_count]];
	const IPoint3 &target = p_verts[p_poly_indices[p_j]];

	// Convex or 180-deg collinear vertex.
	if (IPoint3::cross_xz(prev, curr, next) * p_sign >= 0) {
		return (IPoint3::cross_xz(curr, next, target) * p_sign > 0) &&
				(IPoint3::cross_xz(prev, curr, target) * p_sign > 0);
	}

	// Reflex (concave) vertex.
	return !((IPoint3::cross_xz(curr, prev, target) * p_sign >= 0) &&
			(IPoint3::cross_xz(next, curr, target) * p_sign >= 0));
}

i64 PolyGeom::subpoly_area2_xz(const IPoint3 *p_verts, const u32 *p_poly_indices, u32 p_count, u32 p_start_idx, u32 p_end_idx) {
	i64 area2 = 0;
	u32 curr = p_start_idx;
	while (curr != p_end_idx) {
		const u32 next = (curr + 1) % p_count;
		const IPoint3 &a = p_verts[p_poly_indices[curr]];
		const IPoint3 &b = p_verts[p_poly_indices[next]];
		area2 += static_cast<i64>(a.x) * b.z - static_cast<i64>(b.x) * a.z;
		curr = next;
	}
	const IPoint3 &a = p_verts[p_poly_indices[p_end_idx]];
	const IPoint3 &b = p_verts[p_poly_indices[p_start_idx]];
	area2 += static_cast<i64>(a.x) * b.z - static_cast<i64>(b.x) * a.z;
	return area2;
}

bool PolyGeom::is_diagonal_valid_xz(const IPoint3 *p_verts, const u32 *p_poly_indices, u32 p_count, i64 p_sign, u32 p_i, u32 p_j, u64 p_min_area2) {
	if (!in_cone_xz(p_verts, p_poly_indices, p_count, p_sign, p_i, p_j) ||
			!in_cone_xz(p_verts, p_poly_indices, p_count, p_sign, p_j, p_i)) {
		return false;
	}

	const i64 a1 = subpoly_area2_xz(p_verts, p_poly_indices, p_count, p_i, p_j) * p_sign;
	const i64 a2 = subpoly_area2_xz(p_verts, p_poly_indices, p_count, p_j, p_i) * p_sign;
	if (a1 <= 0 || a2 <= 0 || static_cast<u64>(a1) <= p_min_area2 || static_cast<u64>(a2) <= p_min_area2) {
		return false;
	}

	const IPoint3 &a = p_verts[p_poly_indices[p_i]];
	const IPoint3 &b = p_verts[p_poly_indices[p_j]];
	for (u32 k = 0; k < p_count; ++k) {
		const u32 k_next = (k + 1) % p_count;
		if (k == p_i || k_next == p_i || k == p_j || k_next == p_j) {
			continue;
		}
		if (IPoint3::segments_intersect_xz(a, b, p_verts[p_poly_indices[k]], p_verts[p_poly_indices[k_next]])) {
			return false;
		}
	}

	return true;
}

} //namespace NavPhysics
