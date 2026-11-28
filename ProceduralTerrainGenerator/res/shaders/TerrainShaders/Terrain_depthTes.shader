#version 450 core
layout(quads, fractional_odd_spacing, ccw) in;
//Depth-only terrain for the shadow cascades (ChunkWorld::DrawShadow): the position of Terrain_evalTes.shader (keep the two the same),
//without the surface map, the biome colors and the outputs the fragment shader of the lit terrain needs

in vec2 TextureCoord[];

uniform sampler2D heightMap;
uniform float heightScale;
uniform float skirtDepth;       //how far below the surface a skirt reaches (world units before model); 0 without skirts
#include "../common/transform.glsl"

void main()
{
    float u = gl_TessCoord.x;
    float v = gl_TessCoord.y;

    vec2 t00 = TextureCoord[0];
    vec2 t01 = TextureCoord[1];
    vec2 t10 = TextureCoord[2];
    vec2 t11 = TextureCoord[3];

    vec2 t0 = (t01 - t00) * u + t00;
    vec2 t1 = (t11 - t10) * u + t10;
    vec2 texCoord = (t1 - t0) * v + t0;

    float height = texture(heightMap, texCoord).r * heightScale;

    vec4 p00 = gl_in[0].gl_Position;
    vec4 p01 = gl_in[1].gl_Position;
    vec4 p10 = gl_in[2].gl_Position;
    vec4 p11 = gl_in[3].gl_Position;

    vec4 p0 = (p01 - p00) * u + p00;
    vec4 p1 = (p11 - p10) * u + p10;
    vec4 p = (p1 - p0) * v + p0;
    p.y = p.y * skirtDepth + height;

    gl_Position = projection * view * (model * p);
}
