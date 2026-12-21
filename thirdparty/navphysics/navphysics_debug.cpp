#include "navphysics_debug.h"
#include "navphysics_log.h"
#include "navphysics_mesh.h"

namespace NavPhysics {

String Debug::poly(const Mesh &p_mesh, u32 p_poly_id, bool p_ceiling) {
	String sz = String("[ ") + p_poly_id + " ] ";

	const Poly &poly = p_mesh.get_poly(p_poly_id, p_ceiling);

	for (u32 n = 0; n < poly.num_inds; n++) {
		u32 idx = poly.first_ind + n;
		u32 vert_id = p_mesh.get_ind(idx, p_ceiling);
		const IPoint3 &pt = p_mesh.get_vert(vert_id, p_ceiling);
		
		sz += String("( ") + (pt/1000) + " ) ";
	}

	return sz;
}

} //namespace NavPhysics
