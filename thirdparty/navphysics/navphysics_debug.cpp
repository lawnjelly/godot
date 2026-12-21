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

String Debug::str(const IPoint3 &p_pt, const char *p_prefix) {
	String sz = String("( ");
	if (p_prefix) {
		sz += String(p_prefix) + " : ";
	}
	sz += String("x ") + p_pt.x / 100 + ", z " + p_pt.z / 100 + " .. " + p_pt.y / 100 + " .. )";
	return sz;
}

String Debug::str(const IPoint2 &p_pt, const char *p_prefix) {
	String sz = String("( ");
	if (p_prefix) {
		sz += String(p_prefix) + " : ";
	}
	sz += String("x ") + p_pt.x / 100 + ", z " + p_pt.y / 100 + " )";
	return sz;
}

} //namespace NavPhysics
