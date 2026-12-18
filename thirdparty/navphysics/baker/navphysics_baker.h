// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "../navphysics_common.h"
#include "../navphysics_defines.h"
#include "../navphysics_plane.h"
#include "../navphysics_pointf.h"
#include "../navphysics_pointi.h"
#include "../navphysics_rect.h"
#include "../navphysics_span.h"
#include "../navphysics_vector.h"

#include <unordered_map>

namespace NavPhysics {

// Navmesh generation is inspired by Mikko Mononen's Recast Navigation (zlib license).
// Especially voxellizing to 2D heightfield spans, partitioning into monotone regions,
// tracing and simplifying contours, and triangulating via ear-clipping.

class Baker {
	friend class DropLinks;
	friend class JumpLinks;
	friend class MeshBuilder;
	friend struct DebugProbe;

	// Optionally override with #ifndef NP_TILE_CORE_VOXELS
	static constexpr u32 TILE_CORE_VOXELS = 256;
	static constexpr u32 TILE_MARGIN_VOXELS = 32;
	static constexpr u32 CORE_MIN = TILE_MARGIN_VOXELS;
	static constexpr u32 CORE_MAX = TILE_MARGIN_VOXELS + TILE_CORE_VOXELS;
	static constexpr u32 WIDTH_VOXELS = TILE_CORE_VOXELS + 2 * TILE_MARGIN_VOXELS;
	static constexpr u32 NUM_VOXELS = WIDTH_VOXELS * WIDTH_VOXELS;

	static constexpr i32 ERODE_UNIT = 1000;
	static constexpr i32 ERODE_DIAG = 1414;

public:
	// FINAL OUTPUT
	enum EdgeFlags : u8 {
		EDGE_NONE = 0,
		EDGE_JUMP_DOWN = 1 << 0,
		EDGE_JUMP_UP = 1 << 1,
		EDGE_JUMP_ACCEPT = 1 << 2, // Landing edge for downward jumps.
		EDGE_JUMP_CROSS = 1 << 3, // Edge-to-edge jump across a gap (same height / small step).
	};

	enum TriFlags : u8 {
		TRI_NONE = 0,
		TRI_DOUBLE_SIDED = 1 << 0,
	};

	struct NavPoly {
		u32 first_index = 0;
		u32 num_indices = 0;
	};

	struct NavPolyVert {
		u32 vert = 0; // Index into NavMeshData::vertices
		u8 edge_flags = 0; // EdgeFlags for outgoing edge (this -> next)
	};

	struct DropEdge {
		u32 poly_vert_idx = 0; // Index into NavMeshData::poly_verts (sorted ascending)
		u32 poly_idx = 0; // Owning NavPoly index
		u32 first_drop_poly = 0; // Starting index into NavMeshData::drop_polys
		u16 num_drop_polys = 0; // Number of entries in NavMeshData::drop_polys
	};

	struct JumpLink {
		u32 from_poly_vert_idx = 0; // Index into NavMeshData::poly_verts (sorted ascending)
		u32 to_poly_vert_idx = 0; // Target wall/edge index into NavMeshData::poly_verts
		u32 from_poly_idx = 0; // Owning NavPoly index (source)
		u32 to_poly_idx = 0; // Owning NavPoly index (target)
		u8 flags = 0; // EdgeFlags subset describing the transition (UP / ACCEPT / CROSS)
	};

	struct NavMeshData {
		Vector<IPoint3> vertices;
		Vector<NavPolyVert> poly_verts;
		Vector<NavPoly> polys;
		Vector<DropEdge> drop_edges;
		Vector<u32> drop_polys;
		Vector<JumpLink> jump_links;

		// World bounds & uniform quantization metadata (IPoint3 <-> world FPoint3).
		ModelBound bound;

		// Returns the first JumpLink for p_poly_vert_idx (binary search), or nullptr if none.
		// Iterate forward while link->from_poly_vert_idx == p_poly_vert_idx.
		const JumpLink *find_first_jump_link(u32 p_poly_vert_idx, u32 &r_start_idx) const {
			u32 lo = 0;
			u32 hi = jump_links.size();
			while (lo < hi) {
				const u32 mid = lo + ((hi - lo) >> 1);
				if (jump_links[mid].from_poly_vert_idx < p_poly_vert_idx) {
					lo = mid + 1;
				} else {
					hi = mid;
				}
			}
			if (lo < jump_links.size() && jump_links[lo].from_poly_vert_idx == p_poly_vert_idx) {
				r_start_idx = lo;
				return &jump_links[lo];
			}
			return nullptr;
		}

		const DropEdge *find_drop_edge(u32 p_poly_vert_idx) const {
			u32 lo = 0;
			u32 hi = drop_edges.size();
			while (lo < hi) {
				const u32 mid = lo + ((hi - lo) >> 1);
				const u32 key = drop_edges[mid].poly_vert_idx;
				if (key < p_poly_vert_idx) {
					lo = mid + 1;
				} else if (key > p_poly_vert_idx) {
					hi = mid;
				} else {
					return &drop_edges[mid];
				}
			}
			return nullptr;
		}

		FPoint3 to_world(const IPoint3 &p_pt) const {
			return FPoint3(
					static_cast<freal>(static_cast<f64>(bound.aabb.position.x) + static_cast<f64>(static_cast<i64>(p_pt.x) + bound.quantize_half_range) * bound.quantize_inv_scale_64),
					static_cast<freal>(static_cast<f64>(bound.aabb.position.y) + static_cast<f64>(static_cast<i64>(p_pt.y) + bound.quantize_half_range) * bound.quantize_inv_scale_64),
					static_cast<freal>(static_cast<f64>(bound.aabb.position.z) + static_cast<f64>(static_cast<i64>(p_pt.z) + bound.quantize_half_range) * bound.quantize_inv_scale_64));
		}

		void clear() {
			vertices.clear();
			poly_verts.clear();
			polys.clear();
			drop_edges.clear();
			drop_polys.clear();
			jump_links.clear();
			bound.reset();
		}
	};

	struct Parameters {
		u32 quantize_bits = 19;
		freal voxel_cell_size = 5.0 / 128;
		freal agent_radius = 0.25;
		freal agent_height = 1.0;
		freal max_climb = 0.25;
		freal max_kerb = 0.15; // Max obstacle/lip height ignored by wall erosion and drop checks.
		freal ledge_boost = 0.25; // Outward dilation of open ledges in world units (when !erode_ledges; clamped to <= agent_radius; 0 = disabled).
		freal max_jump_height = 1; // Max upward jump onto a ledge (<= 0 disables jump-up marking)
		freal max_drop_height = 0; // Max downward drop off a ledge (<= 0 allows any drop with a floor below)
		freal max_jump_distance = 0.5; // Max XZ distance in world space between jump edges (<= 0 disables edge-to-edge jump links)
		freal walkable_slope = 45;
		u32 max_verts_per_poly = 6;
		freal max_y_deviation = 0.11; // 0.08
		freal height_smooth_radius = 0.20; // World-space height smoothing radius on walkable spans (0 = disabled).
		freal contour_max_error_voxels = 1.3;
		freal contour_max_edge_length = 0; // 0 is disabled.
		bool input_is_counter_clockwise = true;
		bool erode_ledges = false;
		bool promote_wall_tops = true; // Promote unobstructed tops of vertical/steep walls (fences, poles, wires) to walkable spans.
	};

	struct ContourVert {
		i32 x = 0; // Core tile X in [0 .. 128 * voxel_size_units]
		i32 y = 0; // Quantized integer height
		i32 z = 0; // Core tile Z in [0 .. 128 * voxel_size_units]
		u16 neighbor_reg = 0; // Neighbor region_id across this edge (0 = solid wall / outer tile border)
		u8 edge_flags = 0; // EdgeFlags for incoming segment (prev -> this)
	};

	struct RegionContour {
		u16 region_id = 0;
		Vector<ContourVert> verts;
	};

	struct DebugProbe {
		bool enabled = false;
		IPoint3 center_q;
		i32 radius_vox = 24;
		i32 radius_units = 0;

		bool in_tile = false;
		i32 tile_origin_x = 0;
		i32 tile_origin_z = 0;
		i32 local_x = 0;
		i32 local_z = 0;
		i32 voxel_x = -1;
		i32 voxel_z = -1;

		void reset() {
			enabled = false;
			in_tile = false;
		}

		void setup(const FPoint3 &p_world_pos, i32 p_radius_vox, const FPoint3 &p_raw_center, f64 p_q_scale, i32 p_voxel_size_units) {
			enabled = true;
			center_q.quantize_from(p_world_pos, p_raw_center, p_q_scale);
			radius_vox = p_radius_vox;
			radius_units = p_radius_vox * p_voxel_size_units;
		}

		void begin_tile(const IRect2 &p_tile_rect, i32 p_core_min, i32 p_voxel_size_units) {
			if (!enabled) {
				in_tile = false;
				return;
			}
			in_tile = center_q.x >= p_tile_rect.position.x - radius_units &&
					center_q.x < p_tile_rect.position.x + p_tile_rect.size.x + radius_units &&
					center_q.z >= p_tile_rect.position.y - radius_units &&
					center_q.z < p_tile_rect.position.y + p_tile_rect.size.y + radius_units;
			tile_origin_x = p_tile_rect.position.x;
			tile_origin_z = p_tile_rect.position.y;
			local_x = center_q.x - tile_origin_x;
			local_z = center_q.z - tile_origin_z;
			if (in_tile) {
				const i64 fx = (local_x >= 0) ? (local_x / p_voxel_size_units) : ((local_x - p_voxel_size_units + 1) / p_voxel_size_units);
				const i64 fz = (local_z >= 0) ? (local_z / p_voxel_size_units) : ((local_z - p_voxel_size_units + 1) / p_voxel_size_units);
				voxel_x = p_core_min + static_cast<i32>(fx);
				voxel_z = p_core_min + static_cast<i32>(fz);
			} else {
				voxel_x = -1;
				voxel_z = -1;
			}
		}

		bool is_near_local(i32 p_lx, i32 p_lz) const {
			return Math::uabs64(static_cast<i64>(p_lx) - local_x) <= static_cast<u64>(radius_units) &&
					Math::uabs64(static_cast<i64>(p_lz) - local_z) <= static_cast<u64>(radius_units);
		}

		void dump_voxels(const Baker &p_baker, const char *p_label, i32 p_tile_x, i32 p_tile_y) const;
		void dump_open(const Baker &p_baker, const char *p_label, i32 p_max_vox_r = 4) const;
		void dump_region_grid(const Baker &p_baker, const char *p_label) const;
		void dump_contours(const Baker &p_baker, const char *p_label) const;
		void dump_flagged_edges(const NavMeshData &p_mesh) const;
	};

private:
	DebugProbe dbg;

	struct DropProbe {
		IPoint3 edge_pos;
		i8 out_dx = 0;
		i8 out_dz = 0;
		IPoint3 land_pos;
	};

	struct IntParameters {
		i32 voxel_size_units = 1;
		i32 agent_radius_units = 0;
		i32 erode_radius_milli = 0;
		i32 agent_height_units = 1;
		i32 max_climb_units = 0;
		i32 link_climb_units = 0;
		i32 max_jump_height_units = 0;
		i32 max_drop_height_units = 0;
		i32 max_jump_distance_units = 0;
		i32 max_y_deviation_units = 1;
		i32 merge_eps_units = 1;
		i32 wall_eps_units = 1;
		i32 max_kerb_units = 1;
		i32 ledge_boost_milli = 0;
		i32 contour_max_error_units = 1;
		i32 contour_max_edge_len_units = 0;
		u32 cos_max_slope_sq_q30 = 0;
		u32 min_sin_sq_q30 = 0;
	};

	struct Tri {
		u32 v[3];
	};

	struct WeldKey {
		i32 x = 0, y = 0, z = 0;
		bool operator==(const WeldKey &o) const { return x == o.x && y == o.y && z == o.z; }
	};

	struct WeldKeyHash {
		size_t operator()(const WeldKey &k) const {
			return (static_cast<size_t>(k.x) * 73856093u) ^
					(static_cast<size_t>(k.y) * 19349663u) ^
					(static_cast<size_t>(k.z) * 83492791u);
		}
	};

	struct ErodeNode {
		u32 span_idx = 0;
		i32 dist = 0; // Accumulated distance in milli-voxels (1000 = 1 voxel)
	};

	struct OpenSpan {
		static constexpr i32 OPEN_SKY = INT32_MAX;

		i32 y = 0; // Floor height in quantized integer units
		i32 height = 0; // Vertical clearance up to ceiling (OPEN_SKY if open sky)
		u32 con[4] = {}; // Neighbor OpenSpan index in directions: 0=(-X), 1=(+X), 2=(-Z), 3=(+Z)
		u16 region_id = 0;
		bool eroded = false;
		bool is_kerb = false;
		OpenSpan() {
			con[0] = UINT32_MAX;
			con[1] = UINT32_MAX;
			con[2] = UINT32_MAX;
			con[3] = UINT32_MAX;
		}
	};

	struct OpenCell {
		u32 index = 0; // Starting index in the flat OpenSpan array
		u32 count = 0; // Number of stacked walkable floors in this column
	};

	Vector<OpenSpan> open_spans;
	Vector<OpenCell> open_cells;
	Vector<RegionContour> contours; // Reused per tile

	struct LSpan {
		i32 y_min = 0;
		i32 y_max = 0;
		bool walkable_top = false; // +y floor
		bool walkable_bottom = false; // -y ceiling
		bool operator<(const LSpan &p_o) const {
			if (y_min != p_o.y_min) {
				return y_min < p_o.y_min;
			}
			return y_max < p_o.y_max;
		}
	};

	struct Line {
		Vector<LSpan> spans;
	};

	// Precomputed once per triangle before looping over its 2D voxel bounding box.
	struct TriVoxelCache {
		IPoint3 p[3]; // Tile-expanded-relative XZ, quantized world Y
		i64 area2_xz = 0;
		i64 nx[3] = {};
		i64 nz[3] = {};
		i64 box_r_2[3] = {};
		i64 tri_min_2[3] = {};
		i64 tri_max_2[3] = {};
		bool is_walkable_top = false;
		bool is_walkable_bottom = false;
	};

	class BitVoxels {
		Vector<Line> lines;
		u32 which_line(u32 p_x, u32 p_y) const {
			NP_DEV_ASSERT(p_x < WIDTH_VOXELS);
			NP_DEV_ASSERT(p_y < WIDTH_VOXELS);
			return (p_y * WIDTH_VOXELS) + p_x;
		}

	public:
		BitVoxels() {
			lines.resize(NUM_VOXELS);
		}

		Line &get_line(u32 p_id) {
			return lines[p_id];
		}
		const Line &get_line(u32 p_id) const {
			return lines[p_id];
		}
		Line &get_line_at_pos(const IPoint2 &p_pos) {
			u32 l = which_line(p_pos.x, p_pos.y);
			return lines[l];
		}
		const Line &get_line_at_pos(const IPoint2 &p_pos) const {
			u32 l = which_line(p_pos.x, p_pos.y);
			return lines[l];
		}
		void clear() {
			for (u32 n = 0; n < NUM_VOXELS; n++) {
				lines[n].spans.clear();
			}
		}
	} voxels;

	struct Tile {
		IRect2 expanded_rect;
		IRect2 rect;
		Vector<u32> tris;
	};

	Parameters parameters;
	IntParameters int_params_floor;
	IntParameters int_params_ceiling;

	struct Data {
		i32 tile_width_units = static_cast<i32>(TILE_CORE_VOXELS);
		i32 tile_margin_units = static_cast<i32>(TILE_MARGIN_VOXELS);
		i32 tile_width_expanded_units = static_cast<i32>(WIDTH_VOXELS);
		IPoint2 grid_origin_xz;

		Vector<Tile> tiles;
		IPoint2 tile_dims;
		Tile &get_tile(const IPoint2 &p_loc) {
			u32 id = (p_loc.y * tile_dims.x) + p_loc.x;
			return tiles[id];
		}
	} data;

	/////////////////////////////////////////////////////
	// Smaller version of the voxel spans, lifetime longer than each tile, for baking jump links.
	struct SolidSpan {
		i32 y_min = 0;
		i32 y_max = 0;
	};

	struct SolidGrid {
		u32 width = 0; // tile_dims.x * 128
		u32 height = 0; // tile_dims.y * 128
		Vector<OpenCell> cells; // Reuses { index, count }
		Vector<SolidSpan> spans;

		void init(i32 p_tiles_x, i32 p_tiles_z) {
			width = static_cast<u32>(p_tiles_x) * TILE_CORE_VOXELS;
			height = static_cast<u32>(p_tiles_z) * TILE_CORE_VOXELS;
			cells.resize(width * height);
			spans.clear();
			for (u32 i = 0; i < cells.size(); ++i) {
				cells[i].index = 0;
				cells[i].count = 0;
			}
		}
	} solid_grid;
	/////////////////////////////////////////////////////

	TriVoxelCache prepare_tri_cache(const IPoint3 p[3], u8 p_tri_flags = TRI_NONE) const;
	bool overlaps_voxel_fast(const TriVoxelCache &c, u32 vx, u32 vz) const;

	void _bake_tile(Tile &r_tile, Span<u32> p_indices, const Vector<IPoint3> &p_qverts, Span<u8> p_tri_flags);
	void _bake_tri(Tile &r_tile, const IPoint3 p_c[3], u8 p_tri_flags);
	void _bake_voxel(u32 x, u32 y, const TriVoxelCache &tri);
	void _insert_span(u32 x, u32 y, i32 p_min_y, i32 p_max_y, bool p_walkable_top, bool p_walkable_bottom);

	void _consolidate_spans(u32 p_line_id, i32 merge_eps_units);
	void _build_open_spans(i32 agent_height_units, bool is_ceiling);

	void _promote_wall_top_open_spans(i32 agent_height_units, i32 link_climb_units);
	void _promote_kerb_open_spans(i32 agent_height_units, i32 link_climb_units, i32 max_kerb_units);
	void _link_open_spans(i32 agent_height_units, i32 agent_max_climb_units, i32 max_kerb_units);
	void _smooth_open_span_heights(u32 p_passes, i32 agent_height_units, i32 max_shift_units);

	void _dilate_ledge_open_spans(const IntParameters &p_ip, bool p_is_ceiling);
	void _build_regions_monotone();
	void _erode_walkable_area(i32 erode_radius_milli, i32 agent_height_units, i32 wall_eps_units, bool is_ceiling);
	void _trace_region_contours(Vector<RegionContour> &out_contours, bool p_mark_jump_down,
			i32 p_tile_origin_x = 0, i32 p_tile_origin_z = 0,
			i32 p_min_jump_dy = 0, Vector<DropProbe> *r_drop_probes = nullptr);

	// Triangulation, polygon merging, and welding member helpers
	void _merge_small_regions(u32 min_region_area);

public:
	void bake(const Parameters &p_parameters, Span<u32> p_indices, Span<FPoint3> p_verts, NavMeshData &r_out_floor_mesh, NavMeshData &r_out_ceiling_mesh, Span<u8> p_tri_flags = {});
};

} //namespace NavPhysics
