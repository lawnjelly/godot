#include "navphysics_gizmos.h"
#include "modules/nav_physics/godot/np_block.h"
#include "modules/nav_physics/godot/np_mesh.h"
#include "modules/nav_physics/godot/np_mesh_instance.h"
#include "modules/nav_physics/godot/np_point.h"

NavPhysicsBlockSpatialGizmoPlugin::NavPhysicsBlockSpatialGizmoPlugin() {
	create_material("nav_physics_block_solid_material", EDITOR_DEF("editors/3d_gizmos/gizmo_colors/nav_physics_block", Color(0.5, 1.0, 0.5, 1.0)));
}

bool NavPhysicsBlockSpatialGizmoPlugin::has_gizmo(Spatial *p_spatial) {
	return Object::cast_to<NPBlock>(p_spatial) != nullptr;
}

String NavPhysicsBlockSpatialGizmoPlugin::get_name() const {
	return "NPBlock";
}

int NavPhysicsBlockSpatialGizmoPlugin::get_priority() const {
	return -1;
}

void NavPhysicsBlockSpatialGizmoPlugin::redraw(EditorSpatialGizmo *p_gizmo) {
	p_gizmo->clear();

	NPBlock *block = Object::cast_to<NPBlock>(p_gizmo->get_spatial_node());
	ERR_FAIL_NULL(block);

	Vector2 dims = block->get_dimensions();

	Ref<Material> solid_material = get_material("nav_physics_block_solid_material", p_gizmo);
	p_gizmo->add_solid_box(solid_material, Vector3(dims.x, 1, dims.y));
}

///////////////////////////////////

NavPhysicsPointSpatialGizmoPlugin::NavPhysicsPointSpatialGizmoPlugin() {
	create_material("nav_physics_poi_solid_material", EDITOR_DEF("editors/3d_gizmos/gizmo_colors/nav_physics_point", Color(1.0, 0.5, 0.5, 1.0)));
	//create_icon_material("nav_physics_poi_icon", SpatialEditor::get_singleton()->get_icon("GizmoPortal", "EditorIcons"), true);
}

bool NavPhysicsPointSpatialGizmoPlugin::has_gizmo(Spatial *p_spatial) {
	return Object::cast_to<NPPoint>(p_spatial) != nullptr;
}

String NavPhysicsPointSpatialGizmoPlugin::get_name() const {
	return "NPPoint";
}

int NavPhysicsPointSpatialGizmoPlugin::get_priority() const {
	return -1;
}

void NavPhysicsPointSpatialGizmoPlugin::redraw(EditorSpatialGizmo *p_gizmo) {
	p_gizmo->clear();
	//NPPoint *point = Object::cast_to<NPPoint>(p_gizmo->get_spatial_node());

	//Ref<Material> icon = get_material("nav_physics_poi_icon", p_gizmo);
	//p_gizmo->add_unscaled_billboard(icon, 0.05);

	Ref<Material> solid_material = get_material("nav_physics_poi_solid_material", p_gizmo);
	p_gizmo->add_solid_box(solid_material, Vector3(0.25f, 0.25f, 0.25f));
}

///////////////////////////////////

NavPhysicsMeshSpatialGizmoPlugin::NavPhysicsMeshSpatialGizmoPlugin() {
	create_material("nav_physics_edge_material",
			EDITOR_DEF("editors/3d_gizmos/gizmo_colors/nav_physics_edge", Color(0.5, 1, 0)));
	create_material("nav_physics_external_connection_material",
			EDITOR_DEF("editors/3d_gizmos/gizmo_colors/nav_physics_external_connection", Color(1, 0.7, 0.7)));
	create_material("nav_physics_internal_jump_up_connection_material",
			EDITOR_DEF("editors/3d_gizmos/gizmo_colors/nav_physics_internal_jump_up_connection", Color(1, 0, 1)));
	create_material("nav_physics_internal_jump_down_connection_material",
			EDITOR_DEF("editors/3d_gizmos/gizmo_colors/nav_physics_internal_jump_down_connection", Color(0, 1, 0)));
	create_material("nav_physics_internal_jump_acceptor_connection_material",
			EDITOR_DEF("editors/3d_gizmos/gizmo_colors/nav_physics_internal_jump_acceptor_connection", Color(1.0, 0.2, 0.2)));
	create_material("nav_physics_internal_jump_all_connection_material",
			EDITOR_DEF("editors/3d_gizmos/gizmo_colors/nav_physics_internal_jump_all_connection", Color(0, 0, 1)));

	//create_material("navigation_edge_material_disabled", EDITOR_DEF("editors/3d_gizmos/gizmo_colors/navigation_edge_disabled", Color(0.7, 0.7, 0.7)));
	create_material("nav_physics_solid_material", EDITOR_DEF("editors/3d_gizmos/gizmo_colors/nav_physics_solid", Color(0.5, 1, 1, 0.4)));
	create_material("nav_physics_ceiling_material", EDITOR_DEF("editors/3d_gizmos/gizmo_colors/nav_physics_ceiling", Color(0.5, 0.5, 1, 0.4)));
	//create_material("navigation_solid_material_disabled", EDITOR_DEF("editors/3d_gizmos/gizmo_colors/navigation_solid_disabled", Color(0.7, 0.7, 0.7, 0.4)));
}

bool NavPhysicsMeshSpatialGizmoPlugin::has_gizmo(Spatial *p_spatial) {
	return Object::cast_to<NPMeshInstance>(p_spatial) != nullptr;
}

String NavPhysicsMeshSpatialGizmoPlugin::get_name() const {
	return "NPMeshInstance";
}

int NavPhysicsMeshSpatialGizmoPlugin::get_priority() const {
	return -1;
}

void NavPhysicsMeshSpatialGizmoPlugin::redraw(EditorSpatialGizmo *p_gizmo) {
	// MutexLock guard(_mutex);

	p_gizmo->clear();
	NPMeshInstance *region = Object::cast_to<NPMeshInstance>(p_gizmo->get_spatial_node());

	Ref<NPMesh> mesh = region->get_mesh();
	if (mesh.is_null()) {
		return;
	}

	LocalVector<Vector3> verts = mesh->get_vertices();
	if (!verts.size()) {
		return;
	}
	LocalVector<int> inds = mesh->get_indices();
	if (!inds.size()) {
		return;
	}
	LocalVector<NPMesh::Poly> polys = mesh->get_polys();
	if (!polys.size()) {
		return;
	}

	LocalVector<Vector3> ceil_verts = mesh->get_vertices(true);
	LocalVector<int> ceil_inds = mesh->get_indices(true);
	LocalVector<NPMesh::Poly> ceil_polys = mesh->get_polys(true);

	Span<u32> wall_links = mesh->_get_wall_links();

	PoolVector<Vector3> tmeshfaces;
	//tmeshfaces.resize(inds.size());

	// Display offset.
	Vector3 off(0, 0.25, 0);
	//Vector3 off(0, 0.25, 0);
	Vector3 ceil_off(0, 0.25, 0);

	Vector<Vector3> drop_link_verts;
	Vector<Vector3> jump_link_verts;
	mesh->get_jump_links(drop_link_verts, jump_link_verts);
	for (uint32_t n = 0; n < drop_link_verts.size(); n++) {
		drop_link_verts.set(n, drop_link_verts[n] + off);
	}
	for (uint32_t n = 0; n < jump_link_verts.size(); n++) {
		jump_link_verts.set(n, jump_link_verts[n] + off);
	}

	{
		//		PoolVector<Vector3>::Write tw = tmeshfaces.write();
		//		for (int n = 0; n < inds.size(); n++) {
		//			tw[n] = verts[inds[n]];
		//		}

		for (int n = 0; n < polys.size(); n++) {
			const NPMesh::Poly &p = polys[n];

			int i0 = p.first_index;
			if (i0 >= inds.size())
				continue;
			int ind0 = inds[i0];
			if (ind0 >= verts.size()) {
				continue;
			}

			for (int e = 2; e < p.num_indices; e++) {
				int i1 = e - 1 + p.first_index;
				int i2 = e + p.first_index;

				if (i1 >= inds.size())
					continue;
				if (i2 >= inds.size())
					continue;

				int ind1 = inds[i1];
				int ind2 = inds[i2];

				if ((ind1 >= verts.size()) || (ind2 >= verts.size())) {
					continue;
				}

				tmeshfaces.push_back(verts[ind0] + off);
				tmeshfaces.push_back(verts[ind1] + off);
				tmeshfaces.push_back(verts[ind2] + off);
			}
		}
	}

	/////
	PoolVector<Vector3> ceil_tmeshfaces;

	{
		for (int n = 0; n < ceil_polys.size(); n++) {
			const NPMesh::Poly &p = ceil_polys[n];
			int i0 = p.first_index;
			if (i0 >= ceil_inds.size())
				continue;
			int ind0 = ceil_inds[i0];
			if (ind0 >= ceil_verts.size()) {
				continue;
			}

			for (int e = 2; e < p.num_indices; e++) {
				int i1 = e - 1 + p.first_index;
				int i2 = e + p.first_index;

				if (i1 >= ceil_inds.size())
					continue;
				if (i2 >= ceil_inds.size())
					continue;

				int ind1 = ceil_inds[i1];
				int ind2 = ceil_inds[i2];

				if ((ind1 >= ceil_verts.size()) || (ind2 >= ceil_verts.size())) {
					continue;
				}

				// Reverse so facing groundward...
				ceil_tmeshfaces.push_back(ceil_verts[ind0] - ceil_off);
				ceil_tmeshfaces.push_back(ceil_verts[ind2] - ceil_off);
				ceil_tmeshfaces.push_back(ceil_verts[ind1] - ceil_off);
			}
		}
	}

	////

	Vector<Vector3> lines;
	Vector<Vector3> external_wall_connection_lines;
	Vector<Vector3> jump_up_lines;
	Vector<Vector3> jump_down_lines;
	Vector<Vector3> jump_acceptor_lines;
	Vector<Vector3> jump_all_lines;

	for (int n = 0; n < polys.size(); n++) {
		const NPMesh::Poly &p = polys[n];
		for (int e = 0; e < p.num_indices; e++) {
			int e2 = (e + 1) % p.num_indices;

			int i0 = e + p.first_index;
			int i1 = e2 + p.first_index;

			if (i0 >= inds.size())
				continue;
			if (i1 >= inds.size())
				continue;

			int ind0 = inds[i0];
			int ind1 = inds[i1];

			if ((ind0 >= verts.size()) || (ind1 >= verts.size())) {
				continue;
			}

			if (!wall_links.is_empty()) {
				u32 link = wall_links[i0];

				if (link & (u32)NavPhysics::LinkFlags::LINK_FLAG_EXTERNAL) {
					external_wall_connection_lines.push_back(verts[ind0] + off);
					external_wall_connection_lines.push_back(verts[ind1] + off);
				} else if (link & ((u32)NavPhysics::LinkFlags::LINK_FLAG_INTERNAL_JUMP_DOWN | (u32)NavPhysics::LinkFlags::LINK_FLAG_INTERNAL_JUMP_UP)) {
					jump_all_lines.push_back(verts[ind0] + off);
					jump_all_lines.push_back(verts[ind1] + off);
				} else if (link & (u32)NavPhysics::LinkFlags::LINK_FLAG_INTERNAL_JUMP_UP) {
					jump_up_lines.push_back(verts[ind0] + off);
					jump_up_lines.push_back(verts[ind1] + off);
				} else if (link & (u32)NavPhysics::LinkFlags::LINK_FLAG_INTERNAL_JUMP_DOWN) {
					jump_down_lines.push_back(verts[ind0] + off);
					jump_down_lines.push_back(verts[ind1] + off);
				} else if (link & (u32)NavPhysics::LinkFlags::LINK_FLAG_INTERNAL_JUMP_ACCEPTOR) {
					jump_acceptor_lines.push_back(verts[ind0] + off);
					jump_acceptor_lines.push_back(verts[ind1] + off);
				} else {
					lines.push_back(verts[ind0] + off);
					lines.push_back(verts[ind1] + off);
				}
			} else {
				// No links.
				lines.push_back(verts[ind0] + off);
				lines.push_back(verts[ind1] + off);
			}
		}
	}

	Ref<Material> edge_material = get_material("nav_physics_edge_material", p_gizmo);
	Ref<Material> external_connection_material = get_material("nav_physics_external_connection_material", p_gizmo);
	Ref<Material> jump_up_connection_material = get_material("nav_physics_internal_jump_up_connection_material", p_gizmo);
	Ref<Material> jump_down_connection_material = get_material("nav_physics_internal_jump_down_connection_material", p_gizmo);
	Ref<Material> jump_acceptor_connection_material = get_material("nav_physics_internal_jump_acceptor_connection_material", p_gizmo);
	Ref<Material> jump_all_connection_material = get_material("nav_physics_internal_jump_all_connection_material", p_gizmo);
#if 1
	Ref<TriangleMesh> tmesh = memnew(TriangleMesh);

	Ref<Material> solid_material = get_material("nav_physics_solid_material", p_gizmo);
	Ref<Material> ceiling_material = get_material("nav_physics_ceiling_material", p_gizmo);
	//Ref<Material> solid_material_disabled = get_material("navigation_solid_material_disabled", p_gizmo);

	if (tmeshfaces.size()) {
		tmesh->create(tmeshfaces);
		p_gizmo->add_collision_triangles(tmesh);
	}

	Ref<ArrayMesh> m = memnew(ArrayMesh);
	Array a;
	a.resize(Mesh::ARRAY_MAX);
	a[0] = tmeshfaces;
	m->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, a);
	//m->surface_set_material(0, navmesh->is_enabled() ? solid_material : solid_material_disabled);
	m->surface_set_material(0, solid_material);
	p_gizmo->add_mesh(m);

	if (ceil_tmeshfaces.size()) {
		Ref<ArrayMesh> ceil_m = memnew(ArrayMesh);
		Array ceil_a;
		ceil_a.resize(Mesh::ARRAY_MAX);
		ceil_a[0] = ceil_tmeshfaces;
		ceil_m->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, ceil_a);
		//m->surface_set_material(0, navmesh->is_enabled() ? solid_material : solid_material_disabled);
		ceil_m->surface_set_material(0, ceiling_material);
		p_gizmo->add_mesh(ceil_m);
	}

#endif

	if (lines.size()) {
		p_gizmo->add_lines(lines, edge_material);
	}
	if (external_wall_connection_lines.size()) {
		p_gizmo->add_lines(external_wall_connection_lines, external_connection_material);
	}
	if (jump_up_lines.size()) {
		p_gizmo->add_lines(jump_up_lines, jump_up_connection_material);
	}
	if (jump_down_lines.size()) {
		p_gizmo->add_lines(jump_down_lines, jump_down_connection_material);
	}
	if (jump_acceptor_lines.size()) {
		p_gizmo->add_lines(jump_acceptor_lines, jump_acceptor_connection_material);
	}
	if (jump_all_lines.size()) {
		p_gizmo->add_lines(jump_all_lines, jump_all_connection_material);
	}

	if (jump_link_verts.size()) {
		p_gizmo->add_lines(jump_link_verts, external_connection_material);
	}
	if (drop_link_verts.size()) {
		p_gizmo->add_lines(drop_link_verts, jump_up_connection_material);
	}
}
