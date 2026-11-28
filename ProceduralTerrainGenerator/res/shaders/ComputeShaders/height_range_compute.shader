#version 450 core

// Lowest and highest value of a height map in one workgroup (ChunkWorld::UpdateHeightRange): the water skips the chunks that lie
// entirely above the sea (water_vertex.shader) without reading anything back to the CPU.
// Output: one texel, x = lowest, y = highest.

layout(local_size_x = 256) in;

layout(rg32f, binding = 0) uniform writeonly image2D range;

#include "../common/bindings.glsl"
layout(binding = UNIT_COMPUTE_SOURCE) uniform sampler2D heightMap;

shared float lows[256];
shared float highs[256];

void main()
{
    uint index = gl_LocalInvocationIndex;
    ivec2 size = textureSize(heightMap, 0);
    int count = size.x * size.y;
    float low = 3.0e38, high = -3.0e38;
    for (int i = int(index); i < count; i += 256) {
        float h = texelFetch(heightMap, ivec2(i % size.x, i / size.x), 0).r;
        low = min(low, h);
        high = max(high, h);
    }
    lows[index] = low;
    highs[index] = high;
    barrier();
    for (uint stride = 128u; stride > 0u; stride >>= 1) {
        if (index < stride) {
            lows[index] = min(lows[index], lows[index + stride]);
            highs[index] = max(highs[index], highs[index + stride]);
        }
        barrier();
    }
    if (index == 0u) {
        imageStore(range, ivec2(0), vec4(lows[0], highs[0], 0.0, 0.0));
    }
}
