#pragma once

#include <string>
#include <vector>

#include <GL/glew.h>
#include "glm/glm.hpp"

#include "EngineExport.h"
#include "GpuBindings.h"

//One surface material of the terrain, as listed in res/textures/terrain_materials.json
struct TerrainMaterial {
	std::string name;
	std::string asset;			//folder in res/textures/terrain/
	float tileSize = 4.0f;		//world units covered by one repeat of the texture
	glm::vec3 fallbackColor = glm::vec3(0.5f);
	int cliffMaterial = -1;		//material that replaces this one on steep slopes; the material itself if none is given
	bool loaded = false;		//false if the textures were missing and the layer holds fallbackColor
	float grass = 0.0f;			//blades of grass on it, as a share of the grass density (GrassLayer); 0 = none
	glm::vec3 grassColor = glm::vec3(0.5f);	//fallbackColor unless given
};

//Textures of all terrain materials as two texture arrays (one layer per material) and their parameters in a uniform block:
//	unit albedoUnit: RGB = albedo, A = height (for height-based blending)
//	unit detailUnit: RG = normal XY (OpenGL convention, Z rebuilt in the shader), B = roughness, A = ambient occlusion
//	uniform block binding blockBinding: common/materials.glsl
//The arrays and the block are bound once per frame by Bind, so every terrain shader (TerrainView, ChunkWorld) sees them.
//The textures are not in git (tools/fetch_textures.py); a material without them keeps a flat layer of its fallback color.
class TerrainMaterials
{
public:
	TerrainMaterials() = default;
	~TerrainMaterials();
	TerrainMaterials(const TerrainMaterials&) = delete;
	TerrainMaterials& operator=(const TerrainMaterials&) = delete;

	//Reads the material list and loads the textures (decoded in parallel); missing textures are not an error
	//@param manifestPath - res/textures/terrain_materials.json
	//@param textureDir - folder with one subfolder per material asset
	//@return false only if the list cannot be read or is empty
	bool Initialize(const std::string& manifestPath, const std::string& textureDir);

	//Binds the arrays to albedoUnit / detailUnit and the parameters to blockBinding, uploading them if they changed
	void Bind();

	const std::vector<TerrainMaterial>& GetMaterials() const { return materials; }
	//Texture folders, repeats (with the current "Texture scale") and fallback colors of every material, for the export pack
	//@param metresPerTexel - pixel size of the exported map
	std::vector<engineexport::MaterialTextures> ExportTextures(float metresPerTexel) const;
	//Slopes in radians over which materials give way to their cliff materials (no grass grows on cliffs either)
	glm::vec2 CliffSlopes() const { return glm::radians(glm::vec2(cliffSlopeStart, cliffSlopeEnd)); }

	static constexpr int albedoUnit = binding::unit::materialAlbedo;
	static constexpr int detailUnit = binding::unit::materialDetail;
	static constexpr GLuint blockBinding = binding::ubo::terrainMaterials;
	//Size of the parameter array in the uniform block (MAX_MATERIALS in materials.glsl)
	static constexpr int maxMaterials = 16;

private:
	//The "Materials" tab (RenderPanels::MaterialSettings) edits the display parameters
	friend struct RenderPanels;

	//Mirrors the std140 block TerrainMaterialBlock in materials.glsl
	struct Block {
		glm::vec4 params[maxMaterials];		//x = 1 / tileSize, y = cliff material, z = grass (share of the grass density)
		int materialCount;
		int previewMaterial;
		float textureScale;
		float normalStrength;
		float cliffSlopeStart, cliffSlopeEnd;	//radians
		float heightInfluence;
		float blendDepth;					//0 = plain crossfade instead of height-based blending
		float triplanarStart, triplanarEnd;	//radians
		float specularStrength;
		float farUvScale, farUvMix, farUvStart, farUvEnd;
		float averageStart, averageEnd;
		float macroStrength, macroSize;
		float padding = 0.0f;
	};
	static_assert(sizeof(Block) == 336, "TerrainMaterials::Block must match std140 layout size");

	void UploadBlock();

	std::vector<TerrainMaterial> materials;
	std::string textureFolder;		//Initialize textureDir
	GLuint albedoArray = 0, detailArray = 0, blockBuffer = 0;
	int layerSize = 0;

	//Display parameters, edited by RenderPanels::MaterialSettings (a change sets blockOutdated)
	int previewMaterial = 0;		//material drawn everywhere in the TEXTURED mode, until biomes choose materials
	float textureScale = 1.0f;		//multiplies tileSize of every material
	float normalStrength = 1.0f;	//0 = flat, 1 = normal maps as authored
	//Slopes (degrees) over which materials give way to their cliff materials: none below the start, all above the end
	float cliffSlopeStart = 32.0f, cliffSlopeEnd = 48.0f;
	//Height-based blending: score of a material = weight + heightInfluence * texture height; materials within blendDepth
	//of the best score are mixed. Off = plain crossfade by the weights
	bool heightBlending = true;
	float heightInfluence = 0.5f;
	float blendDepth = 0.15f;
	//Slopes (degrees) over which the side projections fade in (triplanar); below the start only the projection from above
	float triplanarStart = 20.0f, triplanarEnd = 40.0f;
	float specularStrength = 0.5f;	//0 = no sun highlights
	//Anti-tiling (distances in world units before modelScale): a second texture scale mixed in with distance,
	//average colors far away, low-frequency brightness/hue variation
	bool antiTiling = true;
	float farUvScale = 0.27f;		//not a simple fraction, so the repeats of both scales do not line up
	float farUvMix = 0.5f;
	float farUvStart = 30.0f, farUvEnd = 150.0f;
	float averageStart = 800.0f, averageEnd = 2000.0f;
	float macroStrength = 0.15f;
	float macroSize = 150.0f;
	bool blockOutdated = true;
};
