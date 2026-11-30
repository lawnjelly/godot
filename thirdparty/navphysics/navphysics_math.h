// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_typedefs.h"

namespace NavPhysics {

struct IPoint2;

class Math {
	static f32 _fabs(f32 p_v);
	static f64 _fabs(f64 p_v);
	
	static f32 _floor(f32 p_v);
	static f64 _floor(f64 p_v);
	static f32 _ceil(f32 p_v);
	static f64 _ceil(f64 p_v);
	
	static f32 _sin(f32 p_v);
	static f64 _sin(f64 p_v);
	static f32 _cos(f32 p_v);
	static f64 _cos(f64 p_v);
	static f32 _tan(f32 p_v);
	static f64 _tan(f64 p_v);
	
public:
	struct U128 {
		u64 lo = 0;
		u64 hi = 0;
		
		U128() = default;
		constexpr U128(u64 p_lo, u64 p_hi) : lo(p_lo), hi(p_hi) {}
		static constexpr U128 from_u64(u64 p_v) { return U128(p_v, 0); }
		
		bool is_zero() const { return lo == 0 && hi == 0; }
		
		bool operator==(const U128 &p_o) const { return lo == p_o.lo && hi == p_o.hi; }
		bool operator!=(const U128 &p_o) const { return !(*this == p_o); }
		bool operator<(const U128 &p_o) const { return (hi != p_o.hi) ? (hi < p_o.hi) : (lo < p_o.lo); }
		bool operator<=(const U128 &p_o) const { return !(p_o < *this); }
		bool operator>(const U128 &p_o) const { return p_o < *this; }
		bool operator>=(const U128 &p_o) const { return !(*this < p_o); }
		
		U128 operator+(const U128 &p_o) const {
			const u64 nlo = lo + p_o.lo;
			const u64 carry = (nlo < lo) ? 1ULL : 0ULL;
			return U128(nlo, hi + p_o.hi + carry);
		}
		U128 operator-(const U128 &p_o) const {
			const u64 nlo = lo - p_o.lo;
			const u64 borrow = (lo < p_o.lo) ? 1ULL : 0ULL;
			return U128(nlo, hi - p_o.hi - borrow);
		}
		U128 operator<<(u32 p_shift) const {
			if (p_shift == 0) {
				return *this;
			}
			if (p_shift >= 128) {
				return U128(0, 0);
			}
			if (p_shift >= 64) {
				return U128(0, lo << (p_shift - 64));
			}
			return U128(lo << p_shift, (hi << p_shift) | (lo >> (64 - p_shift)));
		}
		U128 operator>>(u32 p_shift) const {
			if (p_shift == 0) {
				return *this;
			}
			if (p_shift >= 128) {
				return U128(0, 0);
			}
			if (p_shift >= 64) {
				return U128(hi >> (p_shift - 64), 0);
			}
			return U128((lo >> p_shift) | (hi << (64 - p_shift)), hi >> p_shift);
		}
		
		static U128 mul_u64(u64 p_a, u64 p_b);
	};
	
	static constexpr f32 NP_CMP_EPSILON = 0.00001;
	
	static constexpr f64 NP_TAU = 6.2831853071795864769252867666;
	static constexpr f64 NP_PI = 3.1415926535897932384626433833;
	static constexpr f64 NP_HALF_PI = NP_PI / 2;
	
	static constexpr f64 NP_NEWELL_NORMAL_THRESHOLD = 1e-7;
	static constexpr u32 NP_Q30_SHIFT = 30;
	static constexpr u64 NP_Q30_ONE = (1ULL << NP_Q30_SHIFT);
	
	static f32 sqrt32(f32 p_v);
	static f64 sqrt64(f64 p_v);
	static freal sqrt_real(freal p_v);
	static freal atan2_real(freal p_a, freal p_b);
	
	static freal sin_real(freal p_v);
	static freal cos_real(freal p_v);
	static freal tan_real(freal p_v);
	
	static freal fabs_real(freal p_v);
	static f32 fabs32(f32 p_v);
	static u32 abs(i32 p_v);
	static u64 abs(i64 p_v);
	static constexpr u64 uabs64(i64 p_v) {
		return (p_v < 0) ? (0ULL - static_cast<u64>(p_v)) : static_cast<u64>(p_v);
	}
	
	static i32 round32(f32 p_v);
	
	static freal floor_real(freal p_v);
	static freal ceil_real(freal p_v);
	
	static double pow(double p_v, double p_factor);
	static float pow(float p_v, float p_factor);
	
	static u32 rand();
	static f32 randf();
	static f32 rand_range(f32 from, f32 to);
	
	static bool is_equal_approx(freal a, freal b, freal tolerance = NP_CMP_EPSILON);
	static bool is_zero_approx(f32 s, f32 tolerance = NP_CMP_EPSILON);
	
	static f32 fmod(f32 p_x, f32 p_y);
	static f32 lerp_angle(f32 p_from, f32 p_to, f32 p_weight);
	static f32 shift_angle(f32 p_from, f32 p_to, f32 p_max_change);
	static f32 normalize_angle(f32 p_angle);
	
	static freal deg2rad(freal p_degrees) { return p_degrees * (freal)(Math::NP_PI / 180.0); }
	
		   // Overflow-safe integer math helpers.
	static u64 isqrt64(u64 p_v);
	static u64 isqrt128(const U128 &p_v);
	static int mul_cmp_u128(const U128 &p_a, const U128 &p_b, const U128 &p_c, const U128 &p_d);
	static U128 abs_dot3_128(i64 p_ax, i64 p_ay, i64 p_az, i64 p_bx, i64 p_by, i64 p_bz);
	static u32 sin_to_sq_q30(freal p_sin);
	static u32 cos_deg_to_sq_q30(freal p_degrees);
	static int compare_sin_turn(i64 p_cross_a, u64 p_len1_sq_a, u64 p_len2_sq_a,
			i64 p_cross_b, u64 p_len1_sq_b, u64 p_len2_sq_b);
	static bool sin_turn_greater_than(i64 p_cross, u64 p_len1_sq, u64 p_len2_sq,
			bool p_thresh_negative, u32 p_thresh_sq_q30);
	
	// More high bitdepth helpers.
	static i64 _round_div_i64(i64 p_num, i64 p_den);
	static u64 _div_u128_u64(const Math::U128 &p_num, u64 p_den);
	
		   // Restriction is from 0 to 1.
	static void restrict_velocity_to_angle(IPoint2 &r_velocity, f32 p_angle, f32 p_restriction);
	static void constrain_velocity_to_angle(IPoint2 &r_velocity, f32 p_angle);
	
	static f32 get_adjusted_friction(f32 p_friction, u32 p_tps);
};

} // namespace NavPhysics
