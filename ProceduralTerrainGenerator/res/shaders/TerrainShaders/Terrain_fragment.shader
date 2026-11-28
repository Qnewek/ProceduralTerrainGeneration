#version 450 core

in vec3 FragPos;
in vec3 aColor;
in float Height;
in vec3 TerrainPos;
in vec2 MapCoord;

out vec4 FragColor;

//Camera, sun and fog (the 2D map has no fog)
#include "../common/frame.glsl"
//Isolines: darken a band of bandWidth every step units of height (bandWidth = 0 disables them)
uniform float step;
uniform float bandWidth;
uniform mat4 model;         //model[0][0] = modelScale (as in the TES)
uniform int displayMode;    //values of utilities::heightMapMode; the colors of the other modes come from the TES
//Share of every material (GpuHeightGenerator::GenerateBiomes): material m in layer m / 4, channel m % 4.
//Without it (no biomes) the TEXTURED mode draws previewMaterial
layout(binding = UNIT_SPLAT) uniform sampler2DArray splatMap;
uniform bool useSplat;
//World units around the camera with blades of grass (GrassLayer), 0 = none: the ground under them gets less light
uniform float grassRange;
uniform float grassShade;   //strength of that for the density and height of the blades, 0–1
//Normal per pixel from the surface map (the TES one is interpolated between vertices, which blurs distant, sparsely tessellated terrain)
layout(binding = UNIT_SURFACE) uniform sampler2D surfaceMap;
//Biome colors per pixel too (mode 3)
layout(binding = UNIT_BIOME_COLORS) uniform sampler2D biomeMap;
//Land cover classes (mode 7, Imported map): the class code of every texel and the color of every code (TerrainView::SetLandCover)
layout(binding = UNIT_LAND_COVER) uniform usampler2D landCoverMap;
uniform bool useLandCover;
uniform vec3 landCoverColors[256];
uniform mat3 normalMatrix;
uniform float heightScale;

#include "../common/sky.glsl"
#include "../common/fog.glsl"
#include "../common/surface.glsl"
#include "../common/materials.glsl"
#include "../common/shadow.glsl"
#include "../common/light.glsl"
#include "../common/brdf.glsl"

const int MODE_BIOMES = 3;
const int MODE_TEXTURED = 6;
const int MODE_LAND_COVER = 7;

//The color of the class of the texel under the pixel (no interpolation between classes); grey without land cover
vec3 landCoverColor()
{
    if (!useLandCover) {
        return vec3(0.5);
    }
    ivec2 size = textureSize(landCoverMap, 0);
    ivec2 texel = clamp(ivec2(MapCoord * vec2(size)), ivec2(0), size - 1);
    return landCoverColors[texelFetch(landCoverMap, texel, 0).r & 255u];
}
//Materials with a smaller share are not sampled
const float MIN_MATERIAL_WEIGHT = 0.01;
//Most materials sampled per pixel
const int SAMPLED_MATERIALS = 4;
const int SPLAT_LAYERS = MAX_MATERIALS / 4;

//Shares of the materials under the pixel from the splat map (material m in layer m / 4, channel m % 4), read once for the textured
//surface and the grass cover; layers past materialCount are not read. Call in uniform control flow (implicit derivatives)
void readSplat(out vec4 splat[SPLAT_LAYERS])
{
    for (int l = 0; l < SPLAT_LAYERS; l++) {
        splat[l] = l * 4 < materialCount ? texture(splatMap, vec3(MapCoord, l)) : vec4(0.0);
    }
}

//Share of material m in the splat map; 0 past materialCount and below MIN_MATERIAL_WEIGHT
float splatShare(vec4 splat[SPLAT_LAYERS], int m)
{
    float share = splat[m >> 2][m & 3];
    return m < materialCount && share >= MIN_MATERIAL_WEIGHT ? share : 0.0;
}

//Share of its weight every material hands over to its cliff material on a slope of this angle to the horizontal (radians)
float cliffShare(float slope)
{
    //Not step(): the isoline uniform "step" hides the built-in function in this shader
    return cliffSlopeEnd > cliffSlopeStart ? smoothstep(cliffSlopeStart, cliffSlopeEnd, slope) : (slope >= cliffSlopeStart ? 1.0 : 0.0);
}

//Surface of the TEXTURED mode:
//1. weights of the materials from the splat map (biomes), or previewMaterial alone
//2. cliffs: on slopes between cliffSlopeStart and cliffSlopeEnd each material hands its weight over to its cliff material
//3. the SAMPLED_MATERIALS strongest materials, mixed by height-based blending (score = weight + heightInfluence * texture height,
//   only materials within blendDepth of the best score show), or by their weights if blendDepth is 0
//@param splat - readSplat (zeros without a splat map); cliff - cliffShare of the surface normal
void texturedSurface(SurfaceSampling p, vec4 splat[SPLAT_LAYERS], float cliff, out vec3 albedo, out vec3 normal, out float occlusion,
    out float roughness)
{
    vec3 surfaceNormal = p.normal;
    float w[MAX_MATERIALS];
    float total = 0.0;
    for (int m = 0; m < MAX_MATERIALS; m++) {
        w[m] = useSplat ? splatShare(splat, m) : 0.0;
        total += w[m];
    }
    if (total <= 0.0) {
        int preview = clamp(previewMaterial, 0, materialCount - 1);
        int target = int(materialParams[preview].y);
        w[preview] = 1.0;
        if (cliff > 0.0 && target != preview) {
            w[preview] -= cliff;
            w[target] += cliff;
        }
    }
    //The weight moved is the share in the splat map, so weight handed to a cliff material is not handed on again
    else if (cliff > 0.0) {
        for (int m = 0; m < materialCount; m++) {
            int target = int(materialParams[m].y);
            float share = splatShare(splat, m);
            if (share > 0.0 && target != m) {
                float moved = share * cliff;
                w[m] -= moved;
                w[target] += moved;
            }
        }
    }

    //The strongest materials, renormalized: one pass keeping them sorted by weight (on ties the lower id first)
    int ids[SAMPLED_MATERIALS];
    float weights[SAMPLED_MATERIALS];
    for (int i = 0; i < SAMPLED_MATERIALS; i++) {
        ids[i] = 0;
        weights[i] = 0.0;
    }
    for (int m = 0; m < materialCount; m++) {
        float x = w[m];
        if (x < MIN_MATERIAL_WEIGHT || x <= weights[SAMPLED_MATERIALS - 1]) {
            continue;
        }
        int i = SAMPLED_MATERIALS - 1;
        while (i > 0 && x > weights[i - 1]) {
            weights[i] = weights[i - 1];
            ids[i] = ids[i - 1];
            i--;
        }
        weights[i] = x;
        ids[i] = m;
    }
    float chosenTotal = 0.0;
    for (int i = 0; i < SAMPLED_MATERIALS; i++) {
        chosenTotal += weights[i];
    }
    if (chosenTotal <= 0.0) {
        int fallback = -1;
        float bestWeight = 0.0;
        for (int m = 0; m < materialCount; m++) {
            if (w[m] > bestWeight) {
                bestWeight = w[m];
                fallback = m;
            }
        }
        if (fallback < 0) {
            fallback = clamp(previewMaterial, 0, materialCount - 1);
        }
        ids[0] = fallback;
        weights[0] = 1.0;
        chosenTotal = 1.0;
    }

    MaterialSample samples[SAMPLED_MATERIALS];
    float scores[SAMPLED_MATERIALS];
    float bestScore = -1.0e30;
    for (int i = 0; i < SAMPLED_MATERIALS; i++) {
        if (weights[i] <= 0.0) {
            continue;
        }
        weights[i] /= chosenTotal;
        samples[i] = sampleMaterial(ids[i], p);
        scores[i] = weights[i] + heightInfluence * samples[i].height;
        bestScore = max(bestScore, scores[i]);
    }

    albedo = vec3(0.0);
    normal = vec3(0.0);
    occlusion = 0.0;
    roughness = 0.0;
    float sum = 0.0;
    for (int i = 0; i < SAMPLED_MATERIALS; i++) {
        if (weights[i] <= 0.0) {
            continue;
        }
        float b = blendDepth > 0.0 ? max(scores[i] - (bestScore - blendDepth), 0.0) : weights[i];
        albedo += b * samples[i].albedo;
        normal += b * samples[i].normal;
        occlusion += b * samples[i].occlusion;
        roughness += b * samples[i].roughness;
        sum += b;
    }
    if (sum > 0.0) {
        albedo = clamp(albedo / sum * macroVariation(p.position), 0.0, 1.0);
        normal = dot(normal, normal) > 0.0 ? normalize(normal) : surfaceNormal;
        occlusion /= sum;
        roughness /= sum;
    }
    else {
        albedo = clamp(samples[0].albedo * macroVariation(p.position), 0.0, 1.0);
        normal = dot(samples[0].normal, samples[0].normal) > 0.0 ? normalize(samples[0].normal) : surfaceNormal;
        occlusion = samples[0].occlusion;
        roughness = samples[0].roughness;
    }
}

//Share of the ground under blades of grass: material weights from the splat map times their grass, with the weight that steep
//slopes hand over to cliff materials (as texturedSurface does) taking the grass of the cliff material. 0 without biomes
//(GrassLayer grows blades only from the splat map; the caller checks useSplat)
//@param splat - readSplat; cliff - cliffShare of the surface normal
float grassCover(vec4 splat[SPLAT_LAYERS], float cliff)
{
    float cover = 0.0;
    float total = 0.0;
    for (int m = 0; m < materialCount; m++) {
        float share = splatShare(splat, m);
        if (share > 0.0) {
            int target = int(materialParams[m].y);
            float grass = target != m ? mix(materialParams[m].z, materialParams[target].z, cliff) : materialParams[m].z;
            cover += share * grass;
            total += share;
        }
    }
    return total > 0.0 ? clamp(cover / total, 0.0, 1.0) : 0.0;
}

void main()
{
    //Shadow map: only the depth counts
    if (depthPass) {
        return;
    }
    vec3 baseColor = displayMode == MODE_BIOMES ? texture(biomeMap, MapCoord).rgb : displayMode == MODE_LAND_COVER ? landCoverColor() : aColor;
    vec3 norm = normalize(normalMatrix * surfaceNormal(texture(surfaceMap, MapCoord), heightScale));
    vec3 geometryNormal = norm;
    float occlusion = 1.0;
    float roughness = 1.0;
    bool textured = displayMode == MODE_TEXTURED;
    //Ground under blades of grass, in the modes that show the surface (not in the analysis ones); fades out where the blades
    //get shorter (grass_compute.shader), by the same horizontal distance
    float grass = 0.0;
    bool grassOn = grassRange > 0.0 && (textured || displayMode == MODE_BIOMES);
    //The splat map and the slope once for both the materials and the grass (all conditions are uniforms: uniform control flow)
    vec4 splat[SPLAT_LAYERS];
    float slope = 0.0;
    float cliff = 0.0;
    if (textured || grassOn) {
        if (useSplat) {
            readSplat(splat);
        }
        else {
            for (int l = 0; l < SPLAT_LAYERS; l++) {
                splat[l] = vec4(0.0);
            }
        }
        //Angle to the vertical, once for the cliffs, the grass and the triplanar projection of the materials
        slope = acos(clamp(norm.y, -1.0, 1.0));
        cliff = cliffShare(slope);
    }
    if (grassOn && useSplat) {
        float flatDistance = length((viewPos - FragPos).xz) / model[0][0];
        float fade = 1.0 - smoothstep(0.8 * grassRange, grassRange, flatDistance);
        grass = fade > 0.0 ? grassCover(splat, cliff) * fade * grassShade : 0.0;
    }
    if (textured) {
        //displayMode is uniform, so the derivatives inside surfaceSampling are taken in uniform control flow
        float viewDistance = length(viewPos - FragPos) / model[0][0];
        texturedSurface(surfaceSampling(TerrainPos, norm, slope, viewDistance), splat, cliff, baseColor, norm, occlusion, roughness);
    }
    else if (step > 0.0 && bandWidth > 0.0) {
        float modHeight = mod(Height, step);
        if (modHeight < bandWidth && Height >= step) {
            baseColor *= 0.5;
        }
    }

    vec3 result = baseColor;
    if (lightOn) {
        float diff = max(dot(norm, light.direction), 0.0);
        //The colors set in the UI change with the sun height, like the sky does
        vec3 ambient = light.ambient * ambientLightTint();
        vec3 sunlight = light.diffuse * directLightTint() * sunShadow(FragPos, geometryNormal, 1);
        //The ground between blades of grass: a low sun crosses more blades before it reaches it, the sky is partly hidden
        float sunUp = clamp(light.direction.y, 0.0, 1.0);
        sunlight *= 1.0 - grass * mix(0.85, 0.45, sunUp);
        ambient *= 1.0 - grass * 0.4;
        result = (ambient * occlusion + sunlight * diff) * baseColor;
        if (textured && diff > 0.0) {
            //Most terrain materials are rough, so the highlight stays a faint sheen there
            result += sunlight * diff * (specularStrength * blinnPhongSpecular(norm, light.direction, normalize(viewPos - FragPos), roughness));
        }
    }

    result = applyFog(result, FragPos);
    FragColor = vec4(result, 1.0);
}
