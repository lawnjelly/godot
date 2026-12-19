// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_pointi.h"

#include <unordered_map>

namespace NavPhysics {

class HashTable_Wall {
	struct WallKey {
		u32 a, b;
		WallKey(u32 p_a, u32 p_b) {
			if (p_a < p_b) {
				a = p_a;
				b = p_b;
			} else {
				a = p_b;
				b = p_a;
			}
		}
		bool operator==(const WallKey &o) const { 
			return a == o.a && b == o.b; 
		}
	};

	struct WallHash {
		size_t operator()(const WallKey &k) const {
			return (static_cast<size_t>(k.a) * 73856093u) ^
					(static_cast<size_t>(k.b) * 19349663u);
		}
	};

	std::unordered_map<WallKey, u32, WallHash> table;

public:
	u32 find(u32 p_a, u32 p_b) const {
		WallKey k(p_a, p_b);

		auto it = table.find(k);
		if (it != table.end()) {
			return it->second;
		}
		return UINT32_MAX;
	}

	void add(u32 p_a, u32 p_b, u32 p_value) {
		WallKey k(p_a, p_b);
		table.insert({ k, p_value });
	}
};

class HashTable_IPoint3 {
	struct IPoint3Hash {
		size_t operator()(const IPoint3 &k) const {
			return (static_cast<size_t>(k.x) * 73856093u) ^
					(static_cast<size_t>(k.y) * 19349663u) ^
					(static_cast<size_t>(k.z) * 83492791u);
		}
	};

	std::unordered_map<IPoint3, u32, IPoint3Hash> table;

public:
	u32 find(const IPoint3 &p_pt) const {
		auto it = table.find(p_pt);
		if (it != table.end()) {
			return it->second;
		}
		return UINT32_MAX;
	}

	void add(const IPoint3 &p_pt, u32 p_value) {
		table.insert({ p_pt, p_value });
	}
};

} //namespace NavPhysics
