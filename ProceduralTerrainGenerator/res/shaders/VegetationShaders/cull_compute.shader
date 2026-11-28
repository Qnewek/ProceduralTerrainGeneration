#version 450 core

//Culling and sorting of the placed vegetation for indirect drawing (VegetationLayer::Draw), in three passes:
//  pass 0 (a workgroup per range): every instance of the ranges in the frustum and in range gets a group (model, variant, level
//         of detail; level 3 = impostor) and its index in the group (atomic count)
//  pass 1 (one workgroup): start of every group in the output, then instanceCount and baseInstance of every command
//  pass 2 (a workgroup per range): every instance kept is copied to the start of its group plus its index
//Seven storage blocks: OpenGL 4.5 guarantees 8 per compute shader (GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS), so small tables share buffers
layout(local_size_x = 64) in;

#include "../common/bindings.glsl"

//Instance: (x, height, z, world units per metre), (yaw, variant, model, layer) = VegetationModels::GpuInstance
struct Instance {
    vec4 positionScale;
    vec4 data;
};
layout(std430, binding = SSBO_CULL_PLACED) readonly buffer Placed { Instance placed[]; };
//Ranges of placed instances to look at; outBase = sum of the counts of the ranges before (index into classified)
struct Range {
    uint first;
    uint count;
    uint outBase;
    uint pad;
};
layout(std430, binding = SSBO_CULL_RANGES) readonly buffer Ranges { Range ranges[]; };
//Per instance of the ranges: (group, index in the group), (CULLED, 0) if not drawn
layout(std430, binding = SSBO_CULL_CLASSIFIED) buffer Classified { uvec2 classified[]; };
//Per group: the count of instances at [g], the start of the group in drawn at [groupCount + g]
layout(std430, binding = SSBO_CULL_GROUPS) coherent buffer Groups { uint groups[]; };
//Tables of the models (VegetationLayer::BuildTables), one after another:
//  per model at [4 m]: first variant, first group, 1 if it has impostors, 0
//  per variant at [variantsAt + 4 v]: float bits of the largest horizontal extent around the base, the lowest and the highest point
//      (metres), its last level of detail
//  per mesh command at [meshGroupsAt + c], per impostor command at [impostorGroupsAt + c]: the group it draws
layout(std430, binding = SSBO_CULL_TABLES) readonly buffer Tables { uint tables[]; };
//The mesh commands (DrawElementsIndirectCommand: count, instanceCount, firstIndex, baseVertex, baseInstance) from [0], then the impostor
//commands (DrawArraysIndirectCommand: count, instanceCount, first, baseInstance) from [impostorCommandsAt]
layout(std430, binding = SSBO_CULL_COMMANDS) buffer Commands { uint commands[]; };
layout(std430, binding = SSBO_CULL_DRAWN) writeonly buffer Drawn { Instance drawn[]; };

const uint CULLED = 0xFFFFFFFFu;
const int IMPOSTOR_LOD = 3;
const int MESH_COMMAND_UINTS = 5;
const int IMPOSTOR_COMMAND_UINTS = 4;

uniform int pass;
uniform vec3 eye;               //camera before modelScale
uniform vec4 planes[6];         //frustum in world units before modelScale (Frustum)
uniform float heightScale;
//Per layer: squared distances in world units from which LOD 1, LOD 2 and impostors are used, and beyond which nothing is drawn
uniform vec4 rangeSquared[3];
uniform bool impostorsOn;
uniform int groupCount;
uniform int meshCommandCount;
uniform int impostorCommandCount;
uniform int variantsAt;
uniform int meshGroupsAt;
uniform int impostorGroupsAt;
uniform int impostorCommandsAt;

bool InFrustum(vec3 boxMin, vec3 boxMax)
{
    for (int i = 0; i < 6; i++) {
        vec4 p = planes[i];
        vec3 corner = vec3(p.x >= 0.0 ? boxMax.x : boxMin.x, p.y >= 0.0 ? boxMax.y : boxMin.y, p.z >= 0.0 ? boxMax.z : boxMin.z);
        if (dot(p.xyz, corner) + p.w < 0.0) {
            return false;
        }
    }
    return true;
}

uint Classify(Instance instance)
{
    vec3 base = instance.positionScale.xyz * vec3(1.0, heightScale, 1.0);
    vec3 offset = base - eye;
    float distanceSquared = dot(offset, offset);
    int layer = int(instance.data.w + 0.5);
    vec4 r = rangeSquared[layer];
    if (distanceSquared > r.w) {
        return CULLED;
    }
    uint model = uint(instance.data.z + 0.5);
    uint variant = uint(instance.data.y + 0.5);
    uint variantBase = tables[4u * model];
    uint groupBase = tables[4u * model + 1u];
    bool hasImpostors = tables[4u * model + 2u] != 0u;
    //The box of the variant turned any way: its largest horizontal extent around the base
    uint v = uint(variantsAt) + 4u * (variantBase + variant);
    vec4 bounds = uintBitsToFloat(uvec4(tables[v], tables[v + 1u], tables[v + 2u], tables[v + 3u]));
    float scale = instance.positionScale.w;
    float reach = bounds.x * scale;
    if (!InFrustum(base + vec3(-reach, bounds.y * scale, -reach), base + vec3(reach, bounds.z * scale, reach))) {
        return CULLED;
    }
    int lod = distanceSquared < r.x ? 0 : distanceSquared < r.y ? 1 : distanceSquared < r.z ? 2 : IMPOSTOR_LOD;
    if (lod == IMPOSTOR_LOD && (!impostorsOn || !hasImpostors)) {
        lod = 2;
    }
    if (lod != IMPOSTOR_LOD) {
        lod = min(lod, int(bounds.w + 0.5));
    }
    return groupBase + variant * 4u + uint(lod);
}

void main()
{
    if (pass == 1) {
        //Few groups: one thread sums them, then all fill the commands
        if (gl_LocalInvocationIndex == 0u) {
            uint sum = 0u;
            for (int g = 0; g < groupCount; g++) {
                groups[groupCount + g] = sum;
                sum += groups[g];
            }
            memoryBarrierBuffer();
        }
        barrier();
        for (int c = int(gl_LocalInvocationIndex); c < meshCommandCount; c += 64) {
            uint g = tables[meshGroupsAt + c];
            commands[c * MESH_COMMAND_UINTS + 1] = groups[g];
            commands[c * MESH_COMMAND_UINTS + 4] = groups[uint(groupCount) + g];
        }
        for (int c = int(gl_LocalInvocationIndex); c < impostorCommandCount; c += 64) {
            uint g = tables[impostorGroupsAt + c];
            commands[impostorCommandsAt + c * IMPOSTOR_COMMAND_UINTS + 1] = groups[g];
            commands[impostorCommandsAt + c * IMPOSTOR_COMMAND_UINTS + 3] = groups[uint(groupCount) + g];
        }
        return;
    }

    Range range = ranges[gl_WorkGroupID.x];
    for (uint i = gl_LocalInvocationIndex; i < range.count; i += 64u) {
        Instance instance = placed[range.first + i];
        if (pass == 0) {
            uint group = Classify(instance);
            classified[range.outBase + i] = group == CULLED ? uvec2(CULLED, 0u) : uvec2(group, atomicAdd(groups[group], 1u));
        }
        else {
            uvec2 c = classified[range.outBase + i];
            if (c.x != CULLED) {
                drawn[groups[uint(groupCount) + c.x] + c.y] = instance;
            }
        }
    }
}
