// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#include "navphysics_math.h"
#include "navphysics_mesh.h"
#include <math.h>

namespace NavPhysics {
f32 Math::sqrt32(f32 p_v) {
	return ::sqrt(p_v);
}
f64 Math::sqrt64(f64 p_v) {
	return ::sqrt(p_v);
}
freal Math::sqrt_real(freal p_v) {
	return ::sqrt(p_v);
}

i32 Math::round32(f32 p_v) {
	return ::lround(p_v);
}

freal Math::sin_real(freal p_v) {
	return Math::_sin(p_v);
}

f32 Math::_sin(f32 p_v) {
	return ::sinf(p_v);
}

f64 Math::_sin(f64 p_v) {
	return ::sin(p_v);
}

freal Math::cos_real(freal p_v) {
	return Math::_cos(p_v);
}

f32 Math::_tan(f32 p_v) {
	return ::tanf(p_v);
}

f64 Math::_tan(f64 p_v) {
	return ::tan(p_v);
}

freal Math::tan_real(freal p_v) {
	return Math::_tan(p_v);
}

f32 Math::_cos(f32 p_v) {
	return ::cosf(p_v);
}

f64 Math::_cos(f64 p_v) {
	return ::cos(p_v);
}

f32 Math::fmod(f32 p_x, f32 p_y) {
	return ::fmodf(p_x, p_y);
}

freal Math::atan2_real(freal p_a, freal p_b) {
	return ::atan2(p_a, p_b);
}

u32 Math::abs(i32 p_v) {
	return ::abs(p_v);
}

u64 Math::abs(i64 p_v) {
	return ::abs(p_v);
}

double Math::pow(double p_v, double p_factor) {
	return ::pow(p_v, p_factor);
}

float Math::pow(float p_v, float p_factor) {
	return ::powf(p_v, p_factor);
}

freal Math::floor_real(freal p_v) {
	return Math::_floor(p_v);
}

f32 Math::_floor(f32 p_v) {
	return ::floorf(p_v);
}

f64 Math::_floor(f64 p_v) {
	return ::floor(p_v);
}

f32 Math::_ceil(f32 p_v) {
	return ::ceilf(p_v);
}

f64 Math::_ceil(f64 p_v) {
	return ::ceil(p_v);
}

freal Math::ceil_real(freal p_v) {
	return Math::_ceil(p_v);
}

freal Math::fabs_real(freal p_v) {
	return Math::_fabs(p_v);
}

f32 Math::fabs32(f32 p_v) {
	return ::fabsf(p_v);
}

f32 Math::_fabs(f32 p_v) {
	return ::fabsf(p_v);
}

f64 Math::_fabs(f64 p_v) {
	return ::fabs(p_v);
}

u32 Math::rand() {
	return ::rand();
}

f32 Math::randf() {
	return (f32)rand() / (f32)RAND_MAX;
}

f32 Math::rand_range(f32 from, f32 to) {
	f32 range = to - from;
	f32 x = randf() * range;
	return from + x;
}

bool Math::is_equal_approx(freal a, freal b, freal tolerance) {
	if (a == b) {
		return true;
	}
	return ::fabsf(a - b) <= tolerance;
}

bool Math::is_zero_approx(f32 s, f32 tolerance) {
	return ::fabsf(s) <= tolerance;
}

f32 Math::shift_angle(f32 p_from, f32 p_to, f32 p_max_change) {
	f32 difference = fmod(p_to - p_from, (f32)NP_TAU);
	f32 distance = fmod(2.0f * difference, (f32)NP_TAU) - difference;

	if (distance >= 0) {
		distance = MIN(distance, p_max_change);
	} else {
		distance = MAX(distance, -p_max_change);
	}

	return p_from + distance;
}

f32 Math::lerp_angle(f32 p_from, f32 p_to, f32 p_weight) {
	f32 difference = fmod(p_to - p_from, (f32)NP_TAU);
	f32 distance = fmod(2.0f * difference, (f32)NP_TAU) - difference;
	return p_from + distance * p_weight;
}

f32 Math::normalize_angle(f32 p_angle) {
	f32 a = fmod(p_angle + (f32)NP_PI, (f32)NP_TAU);
	if (a < 0) {
		a += (f32)NP_TAU;
	}
	return a - (f32)NP_PI;
}

void Math::restrict_velocity_to_angle(IPoint2 &r_velocity, f32 p_angle, f32 p_restriction) {
	NP_DEV_ASSERT(p_restriction >= 0);
	if (p_restriction <= 0.001f) {
		return;
	}
	NP_DEV_ASSERT(p_restriction <= 1);

	IPoint2 constrained = r_velocity;
	constrain_velocity_to_angle(constrained, p_angle);

	if (p_restriction > 0.999f) {
		r_velocity = constrained;
		return;
	}

	r_velocity.lerp(constrained, p_restriction);
}

void Math::constrain_velocity_to_angle(IPoint2 &r_velocity, f32 p_angle) {
	u64 sq_before = r_velocity.length_squared();
	f32 length_before = Math::sqrt64(sq_before);

	FPoint2 vel = r_velocity.to_f32();

	FPoint2 restrict_dir;
	restrict_dir.from_angle(p_angle);

	f32 dot = restrict_dir.dot(vel);
	f32 dot_normalized = length_before > 0 ? (dot / length_before) : 0;

	f32 abs_dot = Math::fabs32(dot_normalized);

	// Special case for 90 degrees to the
	if (abs_dot <= 0.01f) {
		r_velocity.zero();
		return;
	}

	// Special case, velocity is aligned with the angle.
	// Shortcut to revent overshooting due to float error.
	if (abs_dot >= (0.99f)) {
		// No change.
		return;
	}

	// The dot is the magnitude of the new direction.
	restrict_dir *= dot;

	IPoint2 new_vel;
	
	new_vel = IPoint2::round_from(restrict_dir);
	u64 sq_after = new_vel.length_squared();

	// Note it is still possible the output could be larger than the input, due to rounding.
	// May or may not be worth checking this.
	// This extra check may not be necessary for high performance
	// (it may not be possible, but just in case, due to rounding).
	if (sq_after < sq_before) {
		r_velocity = new_vel;
	}
}

f32 Math::get_adjusted_friction(f32 p_friction, u32 p_tps) {
	double delta = 1.0 / p_tps;

	double f = 1.0 - p_friction;
	f = Math::pow(f, delta);

	// Fudge.
	//f = Math::pow(f, 0.9);
	return f;

	/*
	// Clamp inputs to safe limits.
	if (p_friction_at_60_tps <= 0.0f || p_friction_at_60_tps >= 1.0f) {
		return p_friction_at_60_tps; // 0 and 1 don't scale
	}

	p_target_tps = MAX(1, p_target_tps);

	// Compute time scale ratio relative to 60 TPS baseline
	f32 time_ratio = static_cast<f32>(p_target_tps) / 60;

	// Apply the analytical exponential scaling formula
	return std::pow(p_friction_at_60_tps, time_ratio);
*/
}

Math::U128 Math::U128::mul_u64(u64 p_a, u64 p_b) {
#if defined(__SIZEOF_INT128__)
	const unsigned __int128 prod = static_cast<unsigned __int128>(p_a) * static_cast<unsigned __int128>(p_b);
	return U128(static_cast<u64>(prod), static_cast<u64>(prod >> 64));
#else
	const u64 a_lo = p_a & 0xFFFFFFFFULL;
	const u64 a_hi = p_a >> 32;
	const u64 b_lo = p_b & 0xFFFFFFFFULL;
	const u64 b_hi = p_b >> 32;

	const u64 p0 = a_lo * b_lo;
	const u64 p1 = a_lo * b_hi;
	const u64 p2 = a_hi * b_lo;
	const u64 p3 = a_hi * b_hi;

	const u64 mid = (p0 >> 32) + (p1 & 0xFFFFFFFFULL) + (p2 & 0xFFFFFFFFULL);
	return U128(
			(p0 & 0xFFFFFFFFULL) | (mid << 32),
			p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32));
#endif
}

u64 Math::isqrt64(u64 p_v) {
	if (p_v == 0) {
		return 0;
	}
	u64 res = 0;
	u64 bit = 1ULL << 62;
	while (bit > p_v) {
		bit >>= 2;
	}
	while (bit != 0) {
		if (p_v >= res + bit) {
			p_v -= res + bit;
			res = (res >> 1) + bit;
		} else {
			res >>= 1;
		}
		bit >>= 2;
	}
	return res;
}

u64 Math::isqrt128(const U128 &p_v) {
	if (p_v.is_zero()) {
		return 0;
	}
	U128 rem = p_v;
	U128 res(0, 0);
	U128 bit(0, 1ULL << 62);
	while (bit > rem) {
		bit = bit >> 2;
	}
	while (!bit.is_zero()) {
		const U128 trial = res + bit;
		if (rem >= trial) {
			rem = rem - trial;
			res = (res >> 1) + bit;
		} else {
			res = res >> 1;
		}
		bit = bit >> 2;
	}
	return res.lo;
}

static void _mul_u128_256(const Math::U128 &p_a, const Math::U128 &p_b, u64 r_out[4]) {
	const Math::U128 p00 = Math::U128::mul_u64(p_a.lo, p_b.lo);
	const Math::U128 p01 = Math::U128::mul_u64(p_a.lo, p_b.hi);
	const Math::U128 p10 = Math::U128::mul_u64(p_a.hi, p_b.lo);
	const Math::U128 p11 = Math::U128::mul_u64(p_a.hi, p_b.hi);

	r_out[0] = p00.lo;

	u64 c1 = 0;
	const u64 s1 = p00.hi + p01.lo;
	if (s1 < p00.hi) {
		c1++;
	}
	const u64 s1b = s1 + p10.lo;
	if (s1b < s1) {
		c1++;
	}
	r_out[1] = s1b;

	u64 c2 = 0;
	const u64 s2 = p01.hi + p10.hi;
	if (s2 < p01.hi) {
		c2++;
	}
	const u64 s2b = s2 + p11.lo;
	if (s2b < s2) {
		c2++;
	}
	const u64 s2c = s2b + c1;
	if (s2c < s2b) {
		c2++;
	}
	r_out[2] = s2c;
	r_out[3] = p11.hi + c2;
}

int Math::mul_cmp_u128(const U128 &p_a, const U128 &p_b, const U128 &p_c, const U128 &p_d) {
	u64 ab[4];
	u64 cd[4];
	_mul_u128_256(p_a, p_b, ab);
	_mul_u128_256(p_c, p_d, cd);
	for (i32 i = 3; i >= 0; --i) {
		if (ab[i] != cd[i]) {
			return (ab[i] < cd[i]) ? -1 : 1;
		}
	}
	return 0;
}

Math::U128 Math::abs_dot3_128(i64 p_ax, i64 p_ay, i64 p_az, i64 p_bx, i64 p_by, i64 p_bz) {
	const i64 a[3] = { p_ax, p_ay, p_az };
	const i64 b[3] = { p_bx, p_by, p_bz };
	U128 pos_sum(0, 0);
	U128 neg_sum(0, 0);

	for (u32 k = 0; k < 3; ++k) {
		if (a[k] == 0 || b[k] == 0) {
			continue;
		}
		const U128 mag = U128::mul_u64(uabs64(a[k]), uabs64(b[k]));
		const bool neg = (a[k] < 0) != (b[k] < 0);
		if (neg) {
			neg_sum = neg_sum + mag;
		} else {
			pos_sum = pos_sum + mag;
		}
	}

	return (pos_sum >= neg_sum) ? (pos_sum - neg_sum) : (neg_sum - pos_sum);
}

u32 Math::sin_to_sq_q30(freal p_sin) {
	const f64 s = (p_sin < 0) ? -static_cast<f64>(p_sin) : static_cast<f64>(p_sin);
	if (s >= 1.0) {
		return static_cast<u32>(NP_Q30_ONE);
	}
	const f64 sq = s * s * static_cast<f64>(NP_Q30_ONE);
	return static_cast<u32>(sq + 0.5);
}

u32 Math::cos_deg_to_sq_q30(freal p_degrees) {
	if (p_degrees <= 0) {
		return static_cast<u32>(NP_Q30_ONE);
	}
	if (p_degrees >= 90) {
		return 0;
	}
	const f64 c = ::cos(static_cast<f64>(p_degrees) * (NP_PI / 180.0));
	const f64 sq = c * c * static_cast<f64>(NP_Q30_ONE);
	return static_cast<u32>(sq + 0.5);
}

int Math::compare_sin_turn(i64 p_cross_a, u64 p_len1_sq_a, u64 p_len2_sq_a,
		i64 p_cross_b, u64 p_len1_sq_b, u64 p_len2_sq_b) {
	const bool valid_a = (p_len1_sq_a > 0) && (p_len2_sq_a > 0);
	const bool valid_b = (p_len1_sq_b > 0) && (p_len2_sq_b > 0);
	if (!valid_a || !valid_b) {
		if (valid_a == valid_b) {
			return 0;
		}
		return valid_a ? 1 : -1;
	}

	const int sign_a = (p_cross_a > 0) ? 1 : ((p_cross_a < 0) ? -1 : 0);
	const int sign_b = (p_cross_b > 0) ? 1 : ((p_cross_b < 0) ? -1 : 0);
	if (sign_a != sign_b) {
		return (sign_a < sign_b) ? -1 : 1;
	}
	if (sign_a == 0) {
		return 0;
	}

	const u64 abs_ca = uabs64(p_cross_a);
	const u64 abs_cb = uabs64(p_cross_b);
	const U128 c_sq_a = U128::mul_u64(abs_ca, abs_ca);
	const U128 c_sq_b = U128::mul_u64(abs_cb, abs_cb);
	const U128 p_a = U128::mul_u64(p_len1_sq_a, p_len2_sq_a);
	const U128 p_b = U128::mul_u64(p_len1_sq_b, p_len2_sq_b);

	const int mag_cmp = mul_cmp_u128(c_sq_a, p_b, c_sq_b, p_a);
	return (sign_a > 0) ? mag_cmp : -mag_cmp;
}

bool Math::sin_turn_greater_than(i64 p_cross, u64 p_len1_sq, u64 p_len2_sq,
		bool p_thresh_negative, u32 p_thresh_sq_q30) {
	if (p_len1_sq == 0 || p_len2_sq == 0) {
		return false;
	}
	if (!p_thresh_negative) {
		if (p_cross <= 0) {
			return false;
		}
		if (p_thresh_sq_q30 == 0) {
			return true;
		}
		const u64 abs_c = uabs64(p_cross);
		const U128 c_sq = U128::mul_u64(abs_c, abs_c);
		const U128 prod = U128::mul_u64(p_len1_sq, p_len2_sq);
		return mul_cmp_u128(c_sq, U128::from_u64(NP_Q30_ONE), prod, U128::from_u64(p_thresh_sq_q30)) > 0;
	} else {
		if (p_cross >= 0) {
			return true;
		}
		const u64 abs_c = uabs64(p_cross);
		const U128 c_sq = U128::mul_u64(abs_c, abs_c);
		const U128 prod = U128::mul_u64(p_len1_sq, p_len2_sq);
		return mul_cmp_u128(c_sq, U128::from_u64(NP_Q30_ONE), prod, U128::from_u64(p_thresh_sq_q30)) < 0;
	}
}

i64 Math::_round_div_i64(i64 p_num, i64 p_den) {
	if (p_num >= 0) {
		return (p_num + (p_den >> 1)) / p_den;
	}
	return -((-p_num + (p_den >> 1)) / p_den);
}

u64 Math::_div_u128_u64(const Math::U128 &p_num, u64 p_den) {
	if (p_num.hi == 0) {
		return p_num.lo / p_den;
	}
#if defined(__SIZEOF_INT128__)
	const unsigned __int128 n = (static_cast<unsigned __int128>(p_num.hi) << 64) | p_num.lo;
	return static_cast<u64>(n / p_den);
#else
	u64 q = 0;
	u64 rem = p_num.hi;
	for (i32 bit = 63; bit >= 0; --bit) {
		const bool msb = (rem >> 63) != 0;
		rem = (rem << 1) | ((p_num.lo >> bit) & 1ULL);
		if (msb || rem >= p_den) {
			rem -= p_den;
			q |= (1ULL << bit);
		}
	}
	return q;
#endif
}


} // namespace NavPhysics
