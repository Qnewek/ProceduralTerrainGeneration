#version 450 core
//Water surface over one ground chunk or a whole map (WaterSurface): a flat quad at waterLevel built from gl_VertexID (triangle strip).
//A chunk whose ground lies entirely above the water gets a quad of zero area outside the view: no fragments at all

#include "../common/frame.glsl"

uniform mat4 model;         //modelScale of the view
uniform vec2 corner;        //world XZ of the quad corner, before modelScale
uniform vec2 size;          //sides of the quad in world units
uniform vec2 uvMin;         //height map coordinates of the corner and of the opposite corner
uniform vec2 uvMax;
uniform float waterLevel;   //world units
uniform float heightScale;
//Lowest and highest map value under the quad (ChunkWorld height range, 1 x 1); only with skipDry
layout(binding = UNIT_WATER_LOWEST) uniform sampler2D heightRange;
uniform bool skipDry;

out vec3 FragPos;           //after modelScale
out vec2 WaterXZ;           //before modelScale, for the waves
out vec2 MapUV;
out vec2 Flow;              //the sea stands still
out float Steep;            //no waterfalls or foam below them on the sea
out float FallFoam;

void main()
{
    Flow = vec2(0.0);
    Steep = 0.0;
    FallFoam = 0.0;
    vec2 local = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    WaterXZ = corner + local * size;
    MapUV = mix(uvMin, uvMax, local);
    vec4 world = model * vec4(WaterXZ.x, waterLevel, WaterXZ.y, 1.0);
    FragPos = world.xyz;
    gl_Position = projection * view * world;
    if (skipDry) {
        //The fragment shader discards where the ground is at or above the water; heightScale may be negative (flipped terrain)
        vec2 range = texelFetch(heightRange, ivec2(0), 0).xy * heightScale;
        if (min(range.x, range.y) >= waterLevel) {
            gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        }
    }
}
