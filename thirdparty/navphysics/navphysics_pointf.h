// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_error.h"
#include "navphysics_math.h"
#include "navphysics_typedefs.h"
#include <cmath>

namespace NavPhysics {
struct [[nodiscard]] FPoint2 {
	static const i32 AXIS_COUNT = 2;
	enum {
		FP_RANGE = NAVPHYSICS_MESH_FP_RANGE,
	};

	union {
		struct
		{
			freal x, y;
		};
		freal coord[2];
	};

	NAVPHYSICS_DECLARE_OPERATORS_2(FPoint2, freal)
	freal length_squared() const { return (x * x) + (y * y); }
	freal length() const { return Math::sqrt_real(length_squared()); }
	freal distance_to(const FPoint2 &p_v) const { return (p_v - *this).length(); }
	freal normalize() {
		freal sl = length_squared();
		if (sl >= Math::NP_CMP_EPSILON) {
			freal l = Math::sqrt_real(sl);
			(*this) /= l;
			return l;
		}
		zero();
		return 0;
	}
	FPoint2 normalized() const {
		FPoint2 res = *this;
		res.normalize();
		return res;
	}
	freal dot(const FPoint2 &p_v) const { return (x * p_v.x) + (y * p_v.y); }
	freal cross(const FPoint2 &p_v) const { return (x * p_v.y) - (y * p_v.x); }
	freal angle() const { return Math::atan2_real(y, x); }
	freal angle_to_point(const FPoint2 &p_v) const { return (p_v - (*this)).angle(); }
	bool is_equal_approx(const FPoint2 &p_v, f32 p_tolerance = Math::NP_CMP_EPSILON) const { return Math::is_equal_approx(x, p_v.x, p_tolerance) && Math::is_equal_approx(y, p_v.y, p_tolerance); }

	void from_angle(freal p_angle) {
		x = Math::cos_real(p_angle);
		y = Math::sin_real(p_angle);
	}
	void lerp(const FPoint2 &p_v, f32 p_fraction) {
		FPoint2 diff = p_v - *this;
		*this = *this + (diff * p_fraction);
	}

	FPoint2() {
		zero();
	}
	FPoint2(freal p_x, freal p_y) {
		x = p_x;
		y = p_y;
	}
};

struct [[nodiscard]] FPoint3 {
	static const i32 AXIS_COUNT = 3;

	union {
		struct
		{
			freal x, y, z;
		};
		freal coord[3];
	};

	NAVPHYSICS_DECLARE_OPERATORS_3(FPoint3, freal)
	freal length_squared() const { return (x * x) + (y * y) + (z * z); }
	freal length() const { return Math::sqrt_real(length_squared()); }
	freal distance_to(const FPoint3 &p_v) const { return (p_v - *this).length(); }
	void normalize() {
		freal sl = length_squared();
		if (sl != 0) {
			freal l = Math::sqrt_real(sl);
			freal inv_l = 1 / l;
			(*this) *= inv_l;
		}
	}
	FPoint3 normalized() const {
		FPoint3 res = *this;
		res.normalize();
		return res;
	}
	FPoint3 cross(const FPoint3 &p_v) const {
		FPoint3 ret(
				(y * p_v.z) - (z * p_v.y),
				(z * p_v.x) - (x * p_v.z),
				(x * p_v.y) - (y * p_v.x));

		return ret;
	}
	freal dot(const FPoint3 &p_v) const { return (x * p_v.x) + (y * p_v.y) + (z * p_v.z); }
	bool is_equal_approx(const FPoint3 &p_v, freal p_tolerance = Math::NP_CMP_EPSILON) const { return Math::is_equal_approx(x, p_v.x, p_tolerance) && Math::is_equal_approx(y, p_v.y, p_tolerance) && Math::is_equal_approx(z, p_v.z, p_tolerance); }

	bool is_zero() const { return (x == 0) && (y == 0) && (z == 0); }
	FPoint3() {
		zero();
	}
	FPoint3(const FPoint2 &p) {
		x = p.x;
		y = 0;
		z = p.y;
	}
	FPoint3(freal p_x, freal p_y, freal p_z) {
		x = p_x;
		y = p_y;
		z = p_z;
	}
	FPoint2 xz() const { return FPoint2::make(x, z); }
	bool isfinite() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }

	freal distance_point_from_triangle(const FPoint3 &p_a, const FPoint3 &p_b, const FPoint3 &p_c) const;
	u32 find_triangle_closest_edge(const FPoint3 &p_a, const FPoint3 &p_b, const FPoint3 &p_c, freal &r_edge_fraction) const;

	// Returns the squared distance to this closest point.
	freal clamped_edge_projection(const FPoint3 &p_a, const FPoint3 &p_b, freal &r_edge_fraction) const;
};

inline FPoint3 operator*(freal lhs, FPoint3 rhs) {
	return rhs * lhs;
}

} // namespace NavPhysics
