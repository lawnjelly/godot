#include "navphysics_debug.h"
#include "navphysics_log.h"
#include "navphysics_mesh.h"

namespace NavPhysics {

String Debug::agent(const Agent &p_agent) {
	String sz = String("agent : ") + str(p_agent.get_pos(), "pos");
	sz += String(", ") + str(p_agent.get_velocity(), "vel");
	return sz;
}

String Debug::agent_2D(const Agent &p_agent) {
	String sz = String("agent  : ") + str(p_agent.get_pos().xz(), "pos");
	sz += String(", ") + str(p_agent.get_velocity().xz(), "vel");
	return sz;
}

String Debug::wall(const Mesh &p_mesh, u32 p_wall_id) {
	const Wall &wall = p_mesh.get_wall(p_wall_id);

	String sz = String("[ wall ") + p_wall_id + " ] ";
	const IPoint3 &pt_a = p_mesh.get_vert(wall.vert_a);
	const IPoint3 &pt_b = p_mesh.get_vert(wall.vert_b);

	sz += str(pt_a, "a", 1000);
	sz += str(pt_b, "b", 1000);
	return sz;
}

String Debug::poly(const Mesh &p_mesh, u32 p_poly_id, bool p_ceiling) {
	String sz = String("[ poly ") + p_poly_id + " ] ";

	const Poly &poly = p_mesh.get_poly(p_poly_id, p_ceiling);

	for (u32 n = 0; n < poly.num_inds; n++) {
		u32 idx = poly.first_ind + n;
		u32 vert_id = p_mesh.get_ind(idx, p_ceiling);
		const IPoint3 &pt = p_mesh.get_vert(vert_id, p_ceiling);

		sz += String("( ") + (pt / 1000) + " ) ";
	}

	return sz;
}

String Debug::str(const IPoint3 &p_pt, const char *p_prefix, i32 p_divisor) {
	String sz = String("( ");
	if (p_prefix) {
		sz += String(p_prefix) + " : ";
	}
	sz += String("x ") + p_pt.x / p_divisor + ", z " + p_pt.z / p_divisor + " .. " + p_pt.y / p_divisor + " .. )";
	return sz;
}

String Debug::str(const IPoint2 &p_pt, const char *p_prefix, i32 p_divisor) {
	String sz = String("( ");
	if (p_prefix) {
		sz += String(p_prefix) + " : ";
	}
	sz += String("x ") + p_pt.x / p_divisor + ", z " + p_pt.y / p_divisor + " )";
	return sz;
}

} //namespace NavPhysics
