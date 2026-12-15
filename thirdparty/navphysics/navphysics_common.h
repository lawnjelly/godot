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
	f64 quantize_scale = 1;
	f64 quantize_inv_scale = 1;

	FPoint3 to_model_space(const IPoint3 &p_pt) const {
		return FPoint3(
				static_cast<freal>(static_cast<f64>(aabb.position.x) + static_cast<f64>(static_cast<i64>(p_pt.x) + quantize_half_range) * quantize_inv_scale),
				static_cast<freal>(static_cast<f64>(aabb.position.y) + static_cast<f64>(static_cast<i64>(p_pt.y) + quantize_half_range) * quantize_inv_scale),
				static_cast<freal>(static_cast<f64>(aabb.position.z) + static_cast<f64>(static_cast<i64>(p_pt.z) + quantize_half_range) * quantize_inv_scale));
	}

	void reset() {
		aabb.zero();
		quantize_bits = 19;
		quantize_half_range = 0;
		quantize_scale = 1;
		quantize_inv_scale = 1;
	}
};

} //namespace NavPhysics
