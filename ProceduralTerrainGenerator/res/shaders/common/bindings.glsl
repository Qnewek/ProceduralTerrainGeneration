//Binding points of all shaders = src/opengl/GpuBindings.h (namespace binding), number for number; a change goes into both.
//Texture units 0..15 (16 per stage in OpenGL 4.5); 13..15 are bound once per frame and read by every lit shader.

//Texture units
#define UNIT_TERRAIN_HEIGHT 0
#define UNIT_OVERLAY_HEIGHT 1
#define UNIT_BIOME_COLORS 2
#define UNIT_SURFACE 3
#define UNIT_MATERIAL_ALBEDO 4
#define UNIT_MATERIAL_DETAIL 5
#define UNIT_SPLAT 6
#define UNIT_LAND_COVER 7

#define UNIT_COMPUTE_SOURCE 0

#define UNIT_PLANT_ALBEDO 7
#define UNIT_PLANT_DETAIL 8
#define UNIT_IMPOSTOR_ALBEDO 9
#define UNIT_IMPOSTOR_NORMAL 10

#define UNIT_WATER_HEIGHT 8
#define UNIT_SCENE_COLOR 9
#define UNIT_SCENE_DEPTH 10
#define UNIT_WATER_LOWEST 11

#define UNIT_GRASS_HEIGHT 8
#define UNIT_GRASS_SURFACE 9
#define UNIT_GRASS_SPLAT 10

#define UNIT_CLOUD_SHAPE 8
#define UNIT_CLOUD_DETAIL 9
#define UNIT_CLOUD_DEPTH 10
#define UNIT_CLOUD_HISTORY 8
#define UNIT_CLOUD_IMAGE 12

#define UNIT_RIVER_MAP 8
#define UNIT_RIVER_LEVELS 9

#define UNIT_CLOUD_WEATHER 13
#define UNIT_SKY_VIEW 14
#define UNIT_SHADOW 15

//Uniform blocks
#define UBO_TERRAIN_MATERIALS 0
#define UBO_FRAME 1

//Shader storage blocks
#define SSBO_WORLD_INPUT 0
#define SSBO_BIOME_TABLE 1
#define SSBO_CLASS_MASKS 2

#define SSBO_EROSION_HEIGHTS 0
#define SSBO_DROPLETS 1

#define SSBO_BLADES 0
#define SSBO_BLADE_COMMAND 1

#define SSBO_CULL_PLACED 0
#define SSBO_CULL_RANGES 1
#define SSBO_CULL_CLASSIFIED 2
#define SSBO_CULL_GROUPS 3
#define SSBO_CULL_TABLES 4
#define SSBO_CULL_COMMANDS 5
#define SSBO_CULL_DRAWN 6
