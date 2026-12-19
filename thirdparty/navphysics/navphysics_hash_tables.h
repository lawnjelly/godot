// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_pointi.h"

#include <unordered_map>

namespace NavPhysics {

class HashTable_IPoint3
{
	struct IPoint3Hash {
		size_t operator()(const IPoint3 &k) const {
			return (static_cast<size_t>(k.x) * 73856093u) ^
					(static_cast<size_t>(k.y) * 19349663u) ^
					(static_cast<size_t>(k.z) * 83492791u);
		}
	};
	
	std::unordered_map<IPoint3, u32, IPoint3Hash> table;
	
public:
	u32 find(const IPoint3 &p_pt) const
	{
		auto it = table.find(p_pt);
		if (it != table.end()) {
			return it->second;
		}
		return UINT32_MAX;
	}
	
	void add(const IPoint3 &p_pt, u32 p_value)
	{
		table.insert({ p_pt, p_value });
	}
};


} //namespace NavPhysics
