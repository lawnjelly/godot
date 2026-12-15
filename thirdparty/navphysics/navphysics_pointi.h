// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_error.h"
#include "navphysics_log.h"
#include "navphysics_pointf.h"
#include "navphysics_typedefs.h"

namespace NavPhysics {

struct [[nodiscard]] IPoint2 {
	static const i32 AXIS_COUNT = 2;
	static const i32 NORMALIZE_RANGE = 65535;
	
	union {
		struct
		{
			i32 x, y;
		};
		i32 coord[2];
	};
	
	NAVPHYSICS_DECLARE_OPERATORS_2(IPoint2, i32)
	u64 length_squared() const { return ((i64)x * x) + ((i64)y * y); }
	freal lengthf_squared() const { return FPoint2::make(x, y).length_squared(); }
	freal lengthf() const { return Math::sqrt_real(lengthf_squared()); }
	freal distancef_to(const IPoint2 &p_v) const { return (p_v - *this).lengthf(); }
	u64 distance_squared_to(const IPoint2 &p_v) const {
		const i64 dx = static_cast<i64>(p_v.x) - x;
		const i64 dy = static_cast<i64>(p_v.y) - y;
		return static_cast<u64>(dx * dx) + static_cast<u64>(dy * dy);
	}
	FPoint2 to_f32() const { return FPoint2::make(x, y); }
	i64 cross(const IPoint2 &p_v) const {
		return ((i64)x * p_v.y) - ((i64)y * p_v.x);
	}
	static i64 cross_2d(const IPoint2 &p_a, const IPoint2 &p_b, const IPoint2 &p_c) {
		return (static_cast<i64>(p_b.x) - p_a.x) * (static_cast<i64>(p_c.y) - p_a.y) -
				(static_cast<i64>(p_b.y) - p_a.y) * (static_cast<i64>(p_c.x) - p_a.x);
	}
	static i64 dot_2d(const IPoint2 &p_a, const IPoint2 &p_b, const IPoint2 &p_c) {
		return (static_cast<i64>(p_b.x) - p_a.x) * (static_cast<i64>(p_c.x) - p_a.x) +
				(static_cast<i64>(p_b.y) - p_a.y) * (static_cast<i64>(p_c.y) - p_a.y);
	}
	static i64 which_side(const IPoint2 &a, const IPoint2 &b, const IPoint2 &c) {
		NP_CHECK_32(b.x, -, a.x);
		NP_CHECK_32(b.y, -, a.y);
		IPoint2 wall_vec = b - a;
		NP_CHECK_32(c.x, -, a.x);
		NP_CHECK_32(c.y, -, a.y);
		IPoint2 pt_vec = c - a;
		
		return wall_vec.cross(pt_vec);
	}
	freal angle() const { return Math::atan2_real(y, x); }
	
	static IPoint2 round_from(const FPoint2 &p_v) {
		IPoint2 t;
		t.x = Math::round32(p_v.x);
		t.y = Math::round32(p_v.y);
		return t;
	}
	static IPoint2 truncate(const FPoint2 &p_pt) { return IPoint2(p_pt.x, p_pt.y); }
	
	void from_angle(freal p_angle) {
		FPoint2 pt;
		pt.from_angle(p_angle);
		pt *= 65535.0f;
		*this = round_from(pt);
	}
	freal normalize_to_scale(freal p_scale) {
		FPoint2 temp = to_f32();
		freal length = temp.normalize();
		temp *= p_scale;
		*this = round_from(temp);
		return length;
	}
	freal normalize() { return normalize_to_scale(NORMALIZE_RANGE); }
	
	i64 dot(const IPoint2 &p_v) const { return ((i64)x * p_v.x) + ((i64)y * p_v.y); }
	
	freal dot_normalized(const IPoint2 &p_o) const {
		FPoint2 v0 = to_f32();
		FPoint2 v1 = p_o.to_f32();
		v0.normalize();
		v1.normalize();
		return v0.dot(v1);
	}
	
	void lerp(const IPoint2 &p_o, f32 p_fraction) {
		FPoint2 a = to_f32();
		FPoint2 b = p_o.to_f32();
		a.lerp(b, p_fraction);
		
		*this = round_from(a);
	}
	
	void clamp(const IPoint2 &p_min, const IPoint2 &p_max) {
		x = CLAMP(x, p_min.x, p_max.x);
		y = CLAMP(y, p_min.y, p_max.y);
	}
	
	bool is_within_fp_range() const {
		return (x >= -NAVPHYSICS_MESH_FP_RANGE_WITH_LIP) && (x <= NAVPHYSICS_MESH_FP_RANGE_WITH_LIP) &&
				(y >= -NAVPHYSICS_MESH_FP_RANGE_WITH_LIP) && (y <= NAVPHYSICS_MESH_FP_RANGE_WITH_LIP);
	}
	
	bool is_zero() const { return (x == 0) && (y == 0); }
	
	IPoint2 readable() const { return *this / 1000000; }
	
	void slide_velocity_on_wall(const IPoint2 &p_wall_a, const IPoint2 &p_wall_b);
	void slide_velocity_on_wall_vec(const IPoint2 &p_wall_vec);
	
	IPoint2() {
		zero();
	}
	constexpr IPoint2(i32 p_x, i32 p_y) : x(p_x), y(p_y) {}
	
//	IPoint2(const FPoint2 &p_pt) {
//		round_from(p_pt);
//	}
	
	static constexpr IPoint2 constant_zero() { return IPoint2(0, 0); }
	static constexpr IPoint2 one() { return IPoint2(1, 1); }
};

struct [[nodiscard]] IPoint3 {
	static const i32 AXIS_COUNT = 3;
	
	union {
		struct
		{
			i32 x, y, z;
		};
		i32 coord[3];
	};
	
	NAVPHYSICS_DECLARE_OPERATORS_3(IPoint3, i32)
	u64 length_squared() const { return ((i64)x * x) + ((i64)y * y) + ((i64)z * z); }
	freal lengthf_squared() const { return FPoint3::make(x, y, z).length_squared(); }
	freal lengthf() const { return Math::sqrt_real(lengthf_squared()); }
	freal distancef_to(const IPoint3 &p_v) const { return (p_v - *this).lengthf(); }
	FPoint3 to_f32() const { return FPoint3::make(x, y, z); }
	void normalize_to_scale(freal p_scale) {
		FPoint3 temp = to_f32();
		temp.normalize();
		temp *= p_scale;
		*this = round_from(temp);
	}
	void normalize() { normalize_to_scale(IPoint2::NORMALIZE_RANGE); }
	bool is_zero() const { return (x == 0) && (y == 0) && (z == 0); }
	
	void clamp_to_fp_range() {
		const i32 r = NAVPHYSICS_MESH_FP_RANGE_WITH_LIP;
		x = CLAMP(x, -r, r);
		y = CLAMP(y, -r, r);
		z = CLAMP(z, -r, r);
	}
	void clamp(const IPoint3 &p_min, const IPoint3 &p_max) {
		x = CLAMP(x, p_min.x, p_max.x);
		y = CLAMP(y, p_min.y, p_max.y);
		z = CLAMP(z, p_min.z, p_max.z);
	}
	
	static IPoint3 round_from(const FPoint3 &p_v) {
		IPoint3 t;
		t.x = Math::round32(p_v.x);
		t.y = Math::round32(p_v.y);
		t.z = Math::round32(p_v.z);
		return t;
	}
	IPoint2 xz() const { return IPoint2(x, z); }
	static IPoint3 from(const IPoint2 &p_pt) { return IPoint3(p_pt.x, 0, p_pt.y); }
	static IPoint3 truncate(const FPoint3 &p_pt) { return IPoint3(p_pt.x, p_pt.y, p_pt.z); }
	
		   // Overflow-safe integer XZ and 3D geometry helpers.
	static i64 cross_xz(const IPoint3 &p_a, const IPoint3 &p_b, const IPoint3 &p_c) {
		return (static_cast<i64>(p_b.x) - p_a.x) * (static_cast<i64>(p_c.z) - p_a.z) -
				(static_cast<i64>(p_b.z) - p_a.z) * (static_cast<i64>(p_c.x) - p_a.x);
	}
	static i64 dot_xz(const IPoint3 &p_a, const IPoint3 &p_b, const IPoint3 &p_c) {
		return (static_cast<i64>(p_b.x) - p_a.x) * (static_cast<i64>(p_c.x) - p_a.x) +
				(static_cast<i64>(p_b.z) - p_a.z) * (static_cast<i64>(p_c.z) - p_a.z);
	}
	static u64 dist_sq_xz(const IPoint3 &p_a, const IPoint3 &p_b) {
		const i64 dx = static_cast<i64>(p_b.x) - p_a.x;
		const i64 dz = static_cast<i64>(p_b.z) - p_a.z;
		return static_cast<u64>(dx * dx) + static_cast<u64>(dz * dz);
	}
	static u64 dist_sq_3d(const IPoint3 &p_a, const IPoint3 &p_b) {
		const i64 dx = static_cast<i64>(p_b.x) - p_a.x;
		const i64 dy = static_cast<i64>(p_b.y) - p_a.y;
		const i64 dz = static_cast<i64>(p_b.z) - p_a.z;
		return static_cast<u64>(dx * dx) + static_cast<u64>(dy * dy) + static_cast<u64>(dz * dz);
	}
	static bool segments_intersect_xz(const IPoint3 &p_a, const IPoint3 &p_b, const IPoint3 &p_c, const IPoint3 &p_d);
	
	void quantize_from(const FPoint3 &p_world, const FPoint3 &p_origin, f64 p_scale);
	FPoint3 dequantize_to(const FPoint3 &p_origin, f64 p_inv_scale) const;
	
	bool is_within_fp_range() const {
		return (x >= -NAVPHYSICS_MESH_FP_RANGE_WITH_LIP) && (x <= NAVPHYSICS_MESH_FP_RANGE_WITH_LIP) &&
				(y >= -NAVPHYSICS_MESH_FP_RANGE_WITH_LIP) && (y <= NAVPHYSICS_MESH_FP_RANGE_WITH_LIP) &&
				(z >= -NAVPHYSICS_MESH_FP_RANGE_WITH_LIP) && (z <= NAVPHYSICS_MESH_FP_RANGE_WITH_LIP);
	}
	
	IPoint3() {
		zero();
	}
	
	constexpr IPoint3(i32 p_x, i32 p_y, i32 p_z) : x(p_x), y(p_y), z(p_z) {}
	
//	IPoint3(const FPoint3 &p_v) {
//		round_from(p_v);
//	}
	
	static constexpr IPoint3 constant_zero() { return IPoint3(0, 0, 0); }
	static constexpr IPoint3 one() { return IPoint3(1, 1, 1); }
};

// Shared integer polygon geometry utilities (used by both Baker and PostProcess).
struct PolyGeom {
	struct MetricsXZ {
		bool dup_vert = false;
		bool has_degenerate_edge = false;
		i64 area2 = 0;
		u64 min_edge_sq = 0;
		u64 max_edge_sq = 0;
		Math::U128 newell_len_sq;
		i64 min_sin_cross = 0;
		u64 min_sin_len1_sq = 0;
		u64 min_sin_len2_sq = 0;
	};
	
	static void calc_poly_metrics_xz(const IPoint3 *p_verts, const u32 *p_poly_indices, u32 p_count, MetricsXZ &r_metrics);
	static bool check_metrics_quality(const MetricsXZ &p_m, bool p_require_strict_convex,
			u64 p_min_edge_sq, u64 p_min_alt_sq,
			bool p_sin_thresh_neg, u32 p_min_sin_sq_q30,
			const Math::U128 &p_min_newell_sq = Math::U128(0, 0));
	static bool is_poly_coplanar_y(const IPoint3 *p_verts, const u32 *p_poly_indices, u32 p_count, u64 p_max_y_deviation);
	static bool in_cone_xz(const IPoint3 *p_verts, const u32 *p_poly_indices, u32 p_count, i64 p_sign, u32 p_i, u32 p_j);
	static i64 subpoly_area2_xz(const IPoint3 *p_verts, const u32 *p_poly_indices, u32 p_count, u32 p_start_idx, u32 p_end_idx);
	static bool is_diagonal_valid_xz(const IPoint3 *p_verts, const u32 *p_poly_indices, u32 p_count, i64 p_sign, u32 p_i, u32 p_j, u64 p_min_area2 = 0);
};

// A way of storing a navigation mesh position WITH the pre-found poly ID.
struct [[nodiscard]] LocalPoint3 {
	IPoint3 pos;
	u32 poly_id = UINT32_MAX;
	
	void blank() {
		pos.zero();
		poly_id = UINT32_MAX;
	}
};

} // namespace NavPhysics
