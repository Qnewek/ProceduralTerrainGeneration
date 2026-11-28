#pragma once

#include <memory>

#include <GL/glew.h>
#include "glm/glm.hpp"

#include "FrameUniforms.h"

class Camera;
class ChunkWorld;
class LightSource;
class Shader;
class TerrainMaterials;
struct TerrainRenderSettings;

//Grass near the camera on the infinite world. Every frame grass_compute.shader goes over the map texels around the camera on each ground
//chunk and appends the blades that grow there (by the materials of the splat map, TerrainMaterial::grass) and are in view to one buffer;
//one indirect draw then builds every blade from its vertex index, with wind in the vertex shader. Nothing is kept between frames and
//nothing is read back, so the grass follows the terrain and its materials at once. Without biomes there is no splat map and no grass.
//Only for the thread owning the GL context
class GrassLayer
{
public:
	GrassLayer();
	~GrassLayer();
	GrassLayer(const GrassLayer&) = delete;
	GrassLayer& operator=(const GrassLayer&) = delete;

	//Places and draws the blades of this frame, within the bounds of the chunks if they have them; nothing in the 2D map
	void Draw(const ChunkWorld& chunks, Camera& camera, const LightSource& light, const TerrainRenderSettings& settings,
		const TerrainMaterials& materials);
	bool ReloadShader();

	void SetEnabled(bool on) { enabled = on; }
	//Blades drawn by the frame before the last Draw (the count comes back from the GPU a frame late)
	int DrawnBlades() const { return drawnBlades; }
	//World units around the camera where Draw puts blades with these settings (TerrainRenderSettings::grassRange), 0 = none
	float DrawnRange(const TerrainRenderSettings& settings) const;
	//How strongly the blades shade the ground under them (TerrainRenderSettings::grassShade): full from 8 blades per m² and 0.3 m blades,
	//weaker for sparser or shorter grass
	float GroundShade() const;

	//Blades in the buffer at most
	static constexpr GLuint capacity = 1u << 20;
	//Vertices of a blade: pairs at 4 heights and the tip (SEGMENTS in grass_vertex.shader)
	static constexpr GLuint bladeVertices = 9;

private:
	//Settings and statistics, in the Vegetation tab (RenderPanels::GrassSettings)
	friend struct RenderPanels;

	bool Initialize();
	void PollStatsRing();

	bool enabled = true;
	float density = 12.0f;		//blades per m² on full grass
	float range = 60.0f;		//metres
	float bladeHeight = 0.45f;	//metres
	float bladeWidth = 0.05f;	//metres
	float windStrength = 0.35f;
	float windSpeed = 1.5f;
	float windAngle = 30.0f;	//degrees, from +X towards +Z

	std::unique_ptr<Shader> placeShader, drawShader;
	static constexpr int statsSlots = 3;
	struct StatsSlot {
		GLuint buffer = 0;
		GLsync fence = nullptr;
	};
	GLuint bladeBuffer = 0, commandBuffer = 0, vao = 0;
	StatsSlot statsRing[statsSlots] = {};
	int statsWrite = 0;
	FrameUniforms frameUniforms;
	bool failed = false;
	int drawnBlades = 0;
};
