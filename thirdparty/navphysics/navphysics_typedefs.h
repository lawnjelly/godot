// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#ifdef DEV_ENABLED
#define NP_DEV_ENABLED

// Optional extra logging.
//#define NP_DEBUG_PATHFINDING
//#define NP_DEBUG_JUMPFINDER

// Excessive checks validate everything to check for bugs.
// Expensive, don't use in normal builds.
//#define NP_DEV_EXCESSIVE_CHECKS
#endif

#include <float.h>
#include <stdint.h>

#include <string.h>
#include <cstddef>
#include <type_traits>

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;

using i8 = int8_t;
using i16 = int16_t;
using i32 = int32_t;
using i64 = int64_t;

#if defined(__GNUC__) || defined(__clang__)
// __int128 is non-standard, should only be compiled in for debugging 64 bit overflow.
using i128 = __int128;
#endif

using f32 = float;
using f64 = double;
using freal = f32;

/////////////////////////////////////////////////////////////
// Changing this has large implications to accuracy etc.
// It should fit within i32, yet have room to spare for extensions.
// Originally developed at 16 bit using 65535.

// The key factor for the largest resolution is OVERFLOW, particularly
// in the `find_lines_intersect_integer()` functions.

// We have now worked out that the absolute maximum range to prevent overflow
// is (1 << 20) -1.
// But this must work including the lip. So we need to use a lower range before expansion.
#define NAVPHYSICS_MESH_FP_RANGE ((1 << 19))

// Adding a manual lip to the navmesh may push the range slightly more than NAVPHYSICS_MESH_FP_RANGE,
// so we account for this in debug checks.
#define NAVPHYSICS_MESH_FP_RANGE_WITH_LIP ((1 << 20) - 1)
/////////////////////////////////////////////////////////////

#if defined(__GNUC__) || defined(__clang__)
#define navphysics_unlikely(x) __builtin_expect(!!(x), 0)
#else
#define navphysics_unlikely(x) (x)
#endif

#if defined(__has_cpp_attribute)
#define NP_HAS_CPP_ATTRIBUTE(m_feature) __has_cpp_attribute(m_feature)
#else
#define NP_HAS_CPP_ATTRIBUTE(m_feature) 0
#endif

#if NP_HAS_CPP_ATTRIBUTE(clang::lifetimebound)
#define _NP_LIFETIME_BOUND_ [[clang::lifetimebound]]
#elif NP_HAS_CPP_ATTRIBUTE(gnu::lifetimebound)
#define _NP_LIFETIME_BOUND_ [[gnu::lifetimebound]]
#elif NP_HAS_CPP_ATTRIBUTE(msvc::lifetimebound)
#define _NP_LIFETIME_BOUND_ [[msvc::lifetimebound]]
#elif NP_HAS_CPP_ATTRIBUTE(lifetimebound)
#define _NP_LIFETIME_BOUND_ [[lifetimebound]]
#else
#define _NP_LIFETIME_BOUND_
#endif

namespace NavPhysics {
template <class T>
struct Comparator {
	bool operator()(const T &p_a, const T &p_b) const { return (p_a < p_b); }
};
} //namespace NavPhysics

#define NAVPHYSICS_OPERATOR_RET(T, OP)               \
	T operator OP(const T &p_v) const {              \
		T res;                                       \
		for (u32 n = 0; n < T::AXIS_COUNT; n++) {    \
			res.coord[n] = coord[n] OP p_v.coord[n]; \
		}                                            \
		return res;                                  \
	}

#define NAVPHYSICS_OPERATOR_IN_PLACE(T, OP)       \
	void operator OP(const T &p_v) {              \
		for (u32 n = 0; n < T::AXIS_COUNT; n++) { \
			coord[n] OP p_v.coord[n];             \
		}                                         \
	}

#define NAVPHYSICS_OPERATOR_RET_COMPONENT(T, OP, COMP) \
	T operator OP(COMP p_v) const {                    \
		T res;                                         \
		for (u32 n = 0; n < T::AXIS_COUNT; n++) {      \
			res.coord[n] = coord[n] OP p_v;            \
		}                                              \
		return res;                                    \
	}

#define NAVPHYSICS_OPERATOR_IN_PLACE_COMPONENT(T, OP, COMP) \
	void operator OP(COMP p_v) {                            \
		for (u32 n = 0; n < T::AXIS_COUNT; n++) {           \
			coord[n] OP p_v;                                \
		}                                                   \
	}

#define NAVPHYSICS_DECLARE_OPERATORS(T, COMP)                       \
	NAVPHYSICS_OPERATOR_RET(T, +)                                   \
	NAVPHYSICS_OPERATOR_RET(T, -)                                   \
	NAVPHYSICS_OPERATOR_RET(T, *)                                   \
	NAVPHYSICS_OPERATOR_RET(T, /)                                   \
	NAVPHYSICS_OPERATOR_IN_PLACE(T, +=)                             \
	NAVPHYSICS_OPERATOR_IN_PLACE(T, -=)                             \
	NAVPHYSICS_OPERATOR_IN_PLACE(T, *=)                             \
	NAVPHYSICS_OPERATOR_IN_PLACE(T, /=)                             \
	NAVPHYSICS_OPERATOR_RET_COMPONENT(T, *, i32)                    \
	NAVPHYSICS_OPERATOR_RET_COMPONENT(T, *, freal)                  \
	NAVPHYSICS_OPERATOR_RET_COMPONENT(T, /, i32)                    \
	NAVPHYSICS_OPERATOR_RET_COMPONENT(T, /, freal)                  \
	NAVPHYSICS_OPERATOR_IN_PLACE_COMPONENT(T, *=, i32)              \
	NAVPHYSICS_OPERATOR_IN_PLACE_COMPONENT(T, *=, freal)            \
	NAVPHYSICS_OPERATOR_IN_PLACE_COMPONENT(T, /=, i32)              \
	NAVPHYSICS_OPERATOR_IN_PLACE_COMPONENT(T, /=, freal)            \
	T operator-() const {                                           \
		T res;                                                      \
		for (u32 n = 0; n < T::AXIS_COUNT; n++) {                   \
			res.coord[n] = -coord[n];                               \
		}                                                           \
		return res;                                                 \
	}                                                               \
	bool operator==(const T &p_v) const {                           \
		for (u32 n = 0; n < T::AXIS_COUNT; n++) {                   \
			if (coord[n] != p_v.coord[n])                           \
				return false;                                       \
		}                                                           \
		return true;                                                \
	}                                                               \
	bool operator!=(const T &p_v) const { return !(*this == p_v); } \
	void fill(COMP p_v) {                                           \
		for (u32 n = 0; n < T::AXIS_COUNT; n++) {                   \
			coord[n] = p_v;                                         \
		}                                                           \
	}                                                               \
	void zero() { fill(0); }                                        \
	const COMP &operator[](u32 p_axis) const {                      \
		NP_DEV_ASSERT(p_axis < T::AXIS_COUNT);                      \
		return coord[p_axis];                                       \
	}                                                               \
	COMP &operator[](u32 p_axis) {                                  \
		NP_DEV_ASSERT(p_axis < T::AXIS_COUNT);                      \
		return coord[p_axis];                                       \
	}

#define NAVPHYSICS_DECLARE_OPERATORS_3(T, COMP)   \
	NAVPHYSICS_DECLARE_OPERATORS(T, COMP)         \
	void set(COMP p_x, COMP p_y, COMP p_z) {      \
		x = p_x;                                  \
		y = p_y;                                  \
		z = p_z;                                  \
	}                                             \
	static T make(COMP p_x, COMP p_y, COMP p_z) { \
		T v;                                      \
		v.set(p_x, p_y, p_z);                     \
		return v;                                 \
	}

#define NAVPHYSICS_DECLARE_OPERATORS_2(T, COMP) \
	NAVPHYSICS_DECLARE_OPERATORS(T, COMP)       \
	void set(COMP p_x, COMP p_y) {              \
		x = p_x;                                \
		y = p_y;                                \
	}                                           \
	static T make(COMP p_x, COMP p_y) {         \
		T v;                                    \
		v.set(p_x, p_y);                        \
		return v;                               \
	}

#ifndef ABS
#define ABS(m_v) (((m_v) < 0) ? (-(m_v)) : (m_v))
#endif

#define ABSDIFF(x, y) (((x) < (y)) ? ((y) - (x)) : ((x) - (y)))

#ifndef SGN
#define SGN(m_v) (((m_v) < 0) ? (-1.0f) : (+1.0f))
#endif

#ifndef MIN
#define MIN(m_a, m_b) (((m_a) < (m_b)) ? (m_a) : (m_b))
#endif

#ifndef MAX
#define MAX(m_a, m_b) (((m_a) > (m_b)) ? (m_a) : (m_b))
#endif

#ifndef CLAMP
#define CLAMP(m_a, m_min, m_max) (((m_a) < (m_min)) ? (m_min) : (((m_a) > (m_max)) ? m_max : m_a))
#endif

/** Generic swap template */
#ifndef SWAP

#define SWAP(m_x, m_y) __swap_tmpl((m_x), (m_y))
template <class T>
inline void __swap_tmpl(T &x, T &y) {
	T aux = x;
	x = y;
	y = aux;
}

#endif // swap

/** get a shift value from a power of 2 */
static inline int np_get_shift_from_power_of_2(unsigned int p_pixel) {
	// return a GL_TEXTURE_SIZE_ENUM

	for (unsigned int i = 0; i < 32; i++) {
		if (p_pixel == (unsigned int)(1 << i)) {
			return i;
		}
	}

	return -1;
}

template <class T>
static T np_nearest_power_of_2_templated(T x) {
	--x;

	// The number of operations on x is the base two logarithm
	// of the p_number of bits in the type. Add three to account
	// for sizeof(T) being in bytes.
	u64 num = np_get_shift_from_power_of_2(sizeof(T)) + 3;

	// If the compiler is smart, it unrolls this loop
	// If its dumb, this is a bit slow.
	for (u64 i = 0; i < num; i++) {
		x |= x >> (1 << i);
	}

	return ++x;
}

// Convenient alternative to a loop copy pattern.
template <typename T>
void np_copy_arr(T *p_dst, const T *p_src, size_t p_num) {
	if constexpr (std::is_trivially_copyable<T>::value) {
		if (p_num) {
			memcpy((uint8_t *)p_dst, (uint8_t *)p_src, p_num * sizeof(T));
		}
	} else {
		for (size_t i = 0; i < p_num; i++) {
			p_dst[i] = p_src[i];
		}
	}
}
