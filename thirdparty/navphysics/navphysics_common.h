// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_defines.h"
#include "navphysics_rect.h"

namespace NavPhysics {

struct ModelBound {
	AABB aabb;
	u32 quantize_bits = 19;
	i32 quantize_half_range = 0;
	f64 quantize_scale_64 = 1;
	f64 quantize_inv_scale_64 = 1;

	// For runtime use.
	FPoint3 midpoint;
	freal quantize_scale = 1;
	freal quantize_inv_scale = 1;
	f64 quantize_inv_scale_squared_64 = 1;

	FPoint3 quantized_to_local_64(const IPoint3 &p_pt) const {
		return FPoint3(
				static_cast<freal>(static_cast<f64>(aabb.position.x) + static_cast<f64>(static_cast<i64>(p_pt.x) + quantize_half_range) * quantize_inv_scale_64),
				static_cast<freal>(static_cast<f64>(aabb.position.y) + static_cast<f64>(static_cast<i64>(p_pt.y) + quantize_half_range) * quantize_inv_scale_64),
				static_cast<freal>(static_cast<f64>(aabb.position.z) + static_cast<f64>(static_cast<i64>(p_pt.z) + quantize_half_range) * quantize_inv_scale_64));
	}

	FPoint3 quantized_to_local(const IPoint3 &p_pt) const {
		FPoint3 pt = p_pt.to_f32();
		pt *= quantize_inv_scale;
		return pt + midpoint;
	}
	FPoint2 quantized_to_local(const IPoint2 &p_pt) const {
		FPoint2 pt = p_pt.to_f32();
		pt *= quantize_inv_scale;
		return pt + midpoint.xz();
	}

	FPoint3 quantized_to_local3(const IPoint2 p_pt) const {
		FPoint2 pt2 = quantized_to_local(p_pt);
		return FPoint3::make(pt2.x, 0, pt2.y);
	}

	i32 local_height_to_quantized(freal p_height) const {
		freal rel = p_height - midpoint.y;
		rel *= quantize_scale;
		i32 h = Math::round32(rel);
		return h;
	}

	IPoint3 local_to_quantized(const FPoint3 &p_pt) const {
		FPoint3 rel = p_pt - midpoint;
		rel *= quantize_scale;
		IPoint3 v = IPoint3::round_from(rel);
		return v;
	}

	IPoint2 local_to_quantized(const FPoint2 &p_pt) const {
		FPoint2 rel = p_pt - midpoint.xz();
		rel *= quantize_scale;
		return IPoint2::round_from(rel);
	}

	i32 dist_to_quantized(freal p_dist) const {
		return Math::round32(p_dist * quantize_scale);
	}

	IPoint3 dist_to_quantized(const FPoint3 &p_pt) const {
		return IPoint3::round_from(p_pt * quantize_scale);
	}

	IPoint2 dist_to_quantized(const FPoint2 &p_pt) const {
		return IPoint2::round_from(p_pt * quantize_scale);
	}

	freal quantized_to_dist(i32 p_v) const {
		return p_v * quantize_inv_scale;
	}

	FPoint3 quantized_to_dist(const IPoint3 &p_pt) const {
		FPoint3 pt = p_pt.to_f32();
		return pt * quantize_inv_scale;
	}

	FPoint2 quantized_to_dist(const IPoint2 &p_pt) const {
		FPoint2 pt = p_pt.to_f32();
		return pt * quantize_inv_scale;
	}

	void reset() {
		aabb.zero();
		quantize_bits = 19;
		quantize_half_range = 0;
		quantize_scale_64 = 1;
		quantize_inv_scale_64 = 1;
	}

	void prepare() {
		midpoint = aabb.get_center_64();

		quantize_scale = quantize_scale_64;
		quantize_inv_scale = quantize_inv_scale_64;
		quantize_inv_scale_squared_64 = quantize_inv_scale_64 * quantize_inv_scale_64;
	}
};

} //namespace NavPhysics
