#pragma once

#include <memory>
#include <vector>

#include <GL/glew.h>
#include "glm/glm.hpp"

#include "FrameUniforms.h"

class Camera;
class ChunkWorld;
class LightSource;
class RiverMap;
class Shader;
class TextureClass;
struct TerrainRenderSettings;

//Water surface at the water level: one quad per ground chunk in range (infinite world) or one over the finished map, drawn after
//everything else with depth test on and no depth writes. The depth of the water comes from the height map under it (color, foam);
//the color and depth of the scene drawn before it are copied first: the ground under the water is that copy shifted by the waves
//(refraction), dimmed by the water along the view ray, and the reflection is traced through the copy (screen-space reflections),
//falling back to the sky where the ray leaves the screen or hits nothing. In the 2D map it is seen from straight above.
//Only for the thread owning the GL context
class WaterSurface
{
public:
	WaterSurface();
	~WaterSurface();
	WaterSurface(const WaterSurface&) = delete;
	WaterSurface& operator=(const WaterSurface&) = delete;

	//Infinite world
	//@param waterLevel - height of the surface in world units (TerrainConfig::WaterHeight() * heightScale)
	//@param rivers - if given, also the water of its rivers and lakes (above the sea)
	void Draw(const ChunkWorld& chunks, Camera& camera, const LightSource& light, const TerrainRenderSettings& settings, float waterLevel,
		const RiverMap* rivers = nullptr);
	//A finished map (TerrainView), height map over all of it
	//@param corner, size - world XZ of its corner and its size, world units before modelScale (TerrainView::GetWorldCorner)
	//@param mapOrigin - world XZ of map position (0, 0), where the river network lies (ChunkWorld::GetMapOrigin)
	//@param flatMin, flatMax - area framed by the 2D map (TerrainView::GetFlatViewMin/Max)
	//@param rivers - as in Draw; only over the map
	void DrawMap(const TextureClass& heightMap, glm::vec2 corner, glm::vec2 size, glm::vec2 mapOrigin, Camera& camera, const LightSource& light,
		const TerrainRenderSettings& settings, float waterLevel, glm::vec2 flatMin, glm::vec2 flatMax, const RiverMap* rivers = nullptr);
	bool ReloadShader();
	//Frees the copies of the scene color and depth (viewport sized); the next Draw makes them again
	void ReleaseSceneCopy();

private:
	//Section "Water" of the Display tab (RenderPanels::WaterSettings)
	friend struct RenderPanels;

	struct Quad {
		const TextureClass* height = nullptr;
		glm::vec2 corner = glm::vec2(0.0f);		//world XZ before modelScale
		glm::vec2 size = glm::vec2(0.0f);
		glm::vec2 uvMin = glm::vec2(0.0f), uvMax = glm::vec2(1.0f);
		//Lowest and highest value of height (ChunkWorld::GroundChunk::heightRange): the quad is skipped where all ground is above the
		//water; nullptr = always drawn
		const TextureClass* heightRange = nullptr;
	};
	//Water of rivers and lakes: the mesh of a RiverMap placed in the world
	struct RiverWater {
		const RiverMap* map = nullptr;
		glm::vec2 mapOrigin = glm::vec2(0.0f);		//world XZ of map position (0, 0), before modelScale
		glm::vec2 clipMin = glm::vec2(-1e30f), clipMax = glm::vec2(1e30f);
	};
	void DrawQuads(const std::vector<Quad>& list, Camera& camera, const LightSource& light, const TerrainRenderSettings& settings, float waterLevel,
		glm::vec2 flatMin, glm::vec2 flatMax, const RiverWater& rivers);
	//Uniforms both water programs share; the program must be bound
	void SetCommonUniforms(Shader& program, const FrameUniforms::Block& block, const glm::ivec4& viewport, const TerrainRenderSettings& settings,
		float waterLevel);
	//Copies the color and depth of the scene in the viewport to sceneColor / sceneDepth; false if there is no viewport
	bool CopyScene(glm::ivec4& viewport);

	bool enabled = true;
	bool reflections = true;
	float clarity = 3.0f;		//metres
	float waveStrength = 1.0f;
	float refraction = 1.0f;
	glm::vec3 shallowColor = glm::vec3(0.10f, 0.42f, 0.42f);
	glm::vec3 deepColor = glm::vec3(0.02f, 0.09f, 0.16f);

	std::unique_ptr<Shader> shader, meshShader;
	GLuint vao = 0;
	GLuint sceneColor = 0, sceneDepth = 0;
	glm::ivec2 sceneSize = glm::ivec2(0);
	FrameUniforms frameUniforms;
	bool failed = false;
	std::vector<Quad> quads;
};
