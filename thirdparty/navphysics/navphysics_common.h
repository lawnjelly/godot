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

	FPoint3 to_model_space_64(const IPoint3 &p_pt) const {
		return FPoint3(
				static_cast<freal>(static_cast<f64>(aabb.position.x) + static_cast<f64>(static_cast<i64>(p_pt.x) + quantize_half_range) * quantize_inv_scale_64),
				static_cast<freal>(static_cast<f64>(aabb.position.y) + static_cast<f64>(static_cast<i64>(p_pt.y) + quantize_half_range) * quantize_inv_scale_64),
				static_cast<freal>(static_cast<f64>(aabb.position.z) + static_cast<f64>(static_cast<i64>(p_pt.z) + quantize_half_range) * quantize_inv_scale_64));
	}

	FPoint3 to_model_space(const IPoint3 &p_pt) const {
		FPoint3 pt = p_pt.to_f32();
		pt *= quantize_inv_scale;
		return pt + midpoint;
	}
	FPoint2 to_model_space(const IPoint2 &p_pt) const {
		FPoint2 pt = p_pt.to_f32();
		pt *= quantize_inv_scale;
		return pt + midpoint.xz();
	}

	i32 height_to_integer_space(freal p_height) const {
		freal rel = p_height - midpoint.y;
		rel *= quantize_scale;
		i32 h = Math::round32(rel);
		return h;
	}

	IPoint3 to_integer_space(const FPoint3 &p_pt) const {
		FPoint3 rel = p_pt - midpoint;
		rel *= quantize_scale;
		IPoint3 v = IPoint3::round_from(rel);
		return v;
	}

	IPoint2 to_integer_space(const FPoint2 &p_pt) const {
		FPoint2 rel = p_pt - midpoint.xz();
		rel *= quantize_scale;
		return IPoint2::round_from(rel);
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
	}
};

} //namespace NavPhysics
