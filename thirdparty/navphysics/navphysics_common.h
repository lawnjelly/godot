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
	
	void reset()
	{
		aabb.zero();
		quantize_bits = 19;
		quantize_half_range = 0;
		quantize_scale = 1;
		quantize_inv_scale = 1;
	}
};


} //namespace NavPhysics
