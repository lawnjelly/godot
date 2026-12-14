#include "np_bake_params.h"

void NPBakeParams_Agent::_bind_methods() {
	BIND_ENUM_CONSTANT(PARAM_AGENT_HEIGHT);
	BIND_ENUM_CONSTANT(PARAM_AGENT_RADIUS);
	BIND_ENUM_CONSTANT(PARAM_AGENT_MAX_CLIMB);
	BIND_ENUM_CONSTANT(PARAM_AGENT_MAX_KERB);
	BIND_ENUM_CONSTANT(PARAM_AGENT_MAX_SLOPE);

	ClassDB::bind_method(D_METHOD("set_param", "param", "value"), &NPBakeParams_Agent::set_param);
	ClassDB::bind_method(D_METHOD("get_param", "param"), &NPBakeParams_Agent::get_param);

	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "height", PROPERTY_HINT_RANGE, "0.0,50.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Agent::PARAM_AGENT_HEIGHT);
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "radius", PROPERTY_HINT_RANGE, "0.0,50.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Agent::PARAM_AGENT_RADIUS);
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "max_climb", PROPERTY_HINT_RANGE, "0.0,50.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Agent::PARAM_AGENT_MAX_CLIMB);
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "max_kerb", PROPERTY_HINT_RANGE, "0.0,50.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Agent::PARAM_AGENT_MAX_KERB);
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "max_slope", PROPERTY_HINT_RANGE, "0.0,90.0,0.01"), "set_param", "get_param", NPBakeParams_Agent::PARAM_AGENT_MAX_SLOPE);
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "max_jump", PROPERTY_HINT_RANGE, "0.0,50.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Agent::PARAM_AGENT_MAX_JUMP);
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "max_drop", PROPERTY_HINT_RANGE, "0.0,50.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Agent::PARAM_AGENT_MAX_DROP);
}

NPBakeParams_Agent::Data::Data() {
	params[PARAM_AGENT_HEIGHT] = 1.5;
	params[PARAM_AGENT_RADIUS] = 0.5;
	params[PARAM_AGENT_MAX_CLIMB] = 0.25;
	params[PARAM_AGENT_MAX_KERB] = 0.15;
	params[PARAM_AGENT_MAX_SLOPE] = 45;
	params[PARAM_AGENT_MAX_JUMP] = 2;
	params[PARAM_AGENT_MAX_DROP] = 0; // unbounded.
}

////////////////////////////////////////////////////////////

void NPBakeParams_Mesh::_bind_methods() {
	BIND_ENUM_CONSTANT(PARAM_CELL_SIZE);
	BIND_ENUM_CONSTANT(PARAM_LEDGE_BOOST);
	//BIND_ENUM_CONSTANT(PARAM_CELL_HEIGHT);
	BIND_ENUM_CONSTANT(PARAM_REGION_MIN_SIZE);
	BIND_ENUM_CONSTANT(PARAM_REGION_MERGE_SIZE);
	BIND_ENUM_CONSTANT(PARAM_EDGE_MAX_LENGTH);
	BIND_ENUM_CONSTANT(PARAM_EDGE_MAX_ERROR);
	BIND_ENUM_CONSTANT(PARAM_VERTS_PER_POLY);
	BIND_ENUM_CONSTANT(PARAM_DETAIL_SAMPLE_DISTANCE);
	BIND_ENUM_CONSTANT(PARAM_DETAIL_SAMPLE_MAX_ERROR);
	BIND_ENUM_CONSTANT(PARAM_EXIT_LIP);

	BIND_ENUM_CONSTANT(BOOL_PARAM_ERODE_LEDGES);

	ClassDB::bind_method(D_METHOD("set_param", "param", "value"), &NPBakeParams_Mesh::set_param);
	ClassDB::bind_method(D_METHOD("get_param", "param"), &NPBakeParams_Mesh::get_param);

	ClassDB::bind_method(D_METHOD("set_bool_param", "param", "enable"), &NPBakeParams_Mesh::set_bool_param);
	ClassDB::bind_method(D_METHOD("get_bool_param", "param"), &NPBakeParams_Mesh::get_bool_param);

	ADD_GROUP("Exit", "exit_");
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "exit_lip", PROPERTY_HINT_RANGE, "0.01,100.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Mesh::PARAM_EXIT_LIP);
	//ADD_PROPERTYI(PropertyInfo(Variant::REAL, "exit_max_step_up", PROPERTY_HINT_RANGE, "0.01,10.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Mesh::PARAM_EXIT_MAX_STEP_UP);
	//ADD_PROPERTYI(PropertyInfo(Variant::REAL, "exit_max_drop", PROPERTY_HINT_RANGE, "0.01,10.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Mesh::PARAM_EXIT_MAX_DROP);

	ADD_GROUP("Cells", "cell_");
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "cell_size", PROPERTY_HINT_RANGE, "0.005,10.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Mesh::PARAM_CELL_SIZE);
	//ADD_PROPERTYI(PropertyInfo(Variant::REAL, "cell_height", PROPERTY_HINT_RANGE, "0.01,10.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Mesh::PARAM_CELL_HEIGHT);

	ADD_GROUP("Regions", "region_");
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "region_min_size", PROPERTY_HINT_RANGE, "0.0,150.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Mesh::PARAM_REGION_MIN_SIZE);
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "region_merge_size", PROPERTY_HINT_RANGE, "0.0,150.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Mesh::PARAM_REGION_MERGE_SIZE);

	ADD_GROUP("Edges", "edge_");
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "edge_max_length", PROPERTY_HINT_RANGE, "0.0,50.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Mesh::PARAM_EDGE_MAX_LENGTH);
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "edge_max_error", PROPERTY_HINT_RANGE, "0.1,3.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Mesh::PARAM_EDGE_MAX_ERROR);

	ADD_GROUP("Polygons", "polygon_");
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "polygon_verts_per_poly", PROPERTY_HINT_RANGE, "3.0,12.0,1.0,or_greater"), "set_param", "get_param", NPBakeParams_Mesh::PARAM_VERTS_PER_POLY);

	ADD_GROUP("Details", "detail_");
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "detail_sample_distance", PROPERTY_HINT_RANGE, "0.1,16.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Mesh::PARAM_DETAIL_SAMPLE_DISTANCE);
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "detail_sample_max_error", PROPERTY_HINT_RANGE, "0.1,16.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Mesh::PARAM_DETAIL_SAMPLE_MAX_ERROR);

	ADD_GROUP("Options", "option_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "option_erode_ledges"), "set_bool_param", "get_bool_param", NPBakeParams_Mesh::BOOL_PARAM_ERODE_LEDGES);
	ADD_PROPERTYI(PropertyInfo(Variant::REAL, "option_ledge_boost", PROPERTY_HINT_RANGE, "0.005,10.0,0.01,or_greater"), "set_param", "get_param", NPBakeParams_Mesh::PARAM_LEDGE_BOOST);
}

NPBakeParams_Mesh::Data::Data() {
	params[PARAM_CELL_SIZE] = 0.25;
	params[PARAM_LEDGE_BOOST] = 0.5;
	//params[PARAM_CELL_HEIGHT] = 0.25;
	params[PARAM_REGION_MIN_SIZE] = 2;
	params[PARAM_REGION_MERGE_SIZE] = 20;
	params[PARAM_EDGE_MAX_LENGTH] = 12;
	params[PARAM_EDGE_MAX_ERROR] = 1.3;
	params[PARAM_VERTS_PER_POLY] = 6;
	params[PARAM_DETAIL_SAMPLE_DISTANCE] = 6;
	params[PARAM_DETAIL_SAMPLE_MAX_ERROR] = 1;
	params[PARAM_EXIT_LIP] = 0.1;
	//params[PARAM_EXIT_MAX_STEP_UP] = 0.5;
	//params[PARAM_EXIT_MAX_DROP] = 1.0;

	bool_params[BOOL_PARAM_ERODE_LEDGES] = false;
}

////////////////////////////////////////////////////////////

void NPBakeParams::_bind_methods() {
	BIND_ENUM_CONSTANT(PARAM_ENABLED_FILTER_LOW_HANGING_OBSTACLES);
	BIND_ENUM_CONSTANT(PARAM_ENABLED_FILTER_LEDGE_SPANS);
	BIND_ENUM_CONSTANT(PARAM_ENABLED_FILTER_WALKABLE_LOW_HEIGHT_SPANS);

	BIND_ENUM_CONSTANT(SAMPLE_PARTITION_WATERSHED);
	BIND_ENUM_CONSTANT(SAMPLE_PARTITION_MONOTONE);
	BIND_ENUM_CONSTANT(SAMPLE_PARTITION_LAYERS);

	BIND_ENUM_CONSTANT(PARSED_GEOMETRY_MESH_INSTANCES);
	BIND_ENUM_CONSTANT(PARSED_GEOMETRY_STATIC_COLLIDERS);
	BIND_ENUM_CONSTANT(PARSED_GEOMETRY_BOTH);

	BIND_ENUM_CONSTANT(SOURCE_GEOMETRY_NAVMESH_CHILDREN);
	BIND_ENUM_CONSTANT(SOURCE_GEOMETRY_GROUPS_WITH_CHILDREN);
	BIND_ENUM_CONSTANT(SOURCE_GEOMETRY_GROUPS_EXPLICIT);
}

NPBakeParams::Data::Data() {
	params_enabled[PARAM_ENABLED_FILTER_LOW_HANGING_OBSTACLES] = false;
	params_enabled[PARAM_ENABLED_FILTER_LEDGE_SPANS] = false;
	params_enabled[PARAM_ENABLED_FILTER_WALKABLE_LOW_HEIGHT_SPANS] = false;
}

void NPBakeParams::set_param_enabled(ParamEnabled p_param, bool p_enabled) {
	data.params_enabled[p_param] = p_enabled;
}

bool NPBakeParams::get_param_enabled(ParamEnabled p_param) const {
	return data.params_enabled[p_param];
}

void NPBakeParams::set_sample_partition_type(SamplePartitionType p_value) {
	ERR_FAIL_INDEX(p_value, SAMPLE_PARTITION_MAX);
	partition_type = p_value;
}

NPBakeParams::SamplePartitionType NPBakeParams::get_sample_partition_type() const {
	return partition_type;
}

void NPBakeParams::set_parsed_geometry_type(ParsedGeometryType p_value) {
	ERR_FAIL_INDEX(p_value, PARSED_GEOMETRY_MAX);
	parsed_geometry_type = p_value;
	//_change_notify();
}

NPBakeParams::ParsedGeometryType NPBakeParams::get_parsed_geometry_type() const {
	return parsed_geometry_type;
}

void NPBakeParams::set_collision_mask(uint32_t p_mask) {
	collision_mask = p_mask;
}

uint32_t NPBakeParams::get_collision_mask() const {
	return collision_mask;
}

void NPBakeParams::set_collision_mask_bit(int p_bit, bool p_value) {
	ERR_FAIL_INDEX_MSG(p_bit, 32, "Collision mask bit must be between 0 and 31 inclusive.");
	uint32_t mask = get_collision_mask();
	if (p_value) {
		mask |= 1 << p_bit;
	} else {
		mask &= ~(1 << p_bit);
	}
	set_collision_mask(mask);
}

bool NPBakeParams::get_collision_mask_bit(int p_bit) const {
	ERR_FAIL_INDEX_V_MSG(p_bit, 32, false, "Collision mask bit must be between 0 and 31 inclusive.");
	return get_collision_mask() & (1 << p_bit);
}

void NPBakeParams::set_source_geometry_mode(SourceGeometryMode p_geometry_mode) {
	ERR_FAIL_INDEX(p_geometry_mode, SOURCE_GEOMETRY_MAX);
	source_geometry_mode = p_geometry_mode;
	//_change_notify();
}

NPBakeParams::SourceGeometryMode NPBakeParams::get_source_geometry_mode() const {
	return source_geometry_mode;
}

void NPBakeParams::set_source_group_name(StringName p_group_name) {
	source_group_name = p_group_name;
}

StringName NPBakeParams::get_source_group_name() const {
	return source_group_name;
}
