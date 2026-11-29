#pragma once

#include <atomic>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <vector>

#include <GL/glew.h>
#include "glm/glm.hpp"

#include "EngineExport.h"
#include "GpuBindings.h"
#include "MaterialSets.h"

//Textures of all terrain materials as two texture arrays (one layer per material) and their parameters in a uniform block:
//	unit albedoUnit: RGB = albedo, A = height (for height-based blending)
//	unit detailUnit: RG = normal XY (OpenGL convention, Z rebuilt in the shader), B = roughness, A = ambient occlusion
//	uniform block binding blockBinding: common/materials.glsl
//The arrays and the block are bound once per frame by Bind, so every terrain shader (TerrainView, ChunkWorld) sees them.
//The materials are those of the active material set (materialsets); every map is resampled to the layer size of the set.
//The textures of the default set are not in git (tools/fetch_textures.py); a material without them keeps a flat layer of its fallback color.
//SwitchSet decodes another set on a worker and Update installs it: the list is replaced and ListVersion grows.
class TerrainMaterials
{
public:
	TerrainMaterials() = default;
	~TerrainMaterials();
	TerrainMaterials(const TerrainMaterials&) = delete;
	TerrainMaterials& operator=(const TerrainMaterials&) = delete;

	//Reads a material set and loads its textures (decoded in parallel, waits for them); missing textures are not an error.
	//A set that cannot be read falls back to the default set
	//@param texturesDir - res/textures (terrain_materials.json, terrain/, sets/)
	//@return false only if no list can be read
	bool Initialize(const std::string& texturesDir, const std::string& setId = materialsets::defaultId);
	//Reads another set now and decodes its textures on a worker; Update installs them. Choosing the set active or being loaded does nothing
	//@return false and error if the set cannot be read (the active set stays)
	bool SwitchSet(const std::string& setId, std::string& error);
	//Reads the active set again (a material was added to it) and decodes it like SwitchSet
	bool ReloadSet(std::string& error);
	//res/textures as given to Initialize
	const std::string& TexturesDir() const { return texturesRoot; }
	//GL thread, every frame: installs a set that finished decoding
	void Update();
	const std::string& ActiveSet() const { return activeSet; }
	//Set being decoded; empty if none
	const std::string& PendingSet() const { return pendingSet; }
	//Sets in res/textures (materialsets::ListSets), read when called
	std::vector<std::string> SetIds() const;
	//Grows with every installed list: material names and the mapping of material numbers (GpuHeightGenerator::SetMaterials) are out of date
	uint64_t ListVersion() const { return listVersion; }
	//Material drawn for numbers past the list
	int Fallback() const { return fallback; }
	//Selects a material by name for the TEXTURED mode preview (remembered if a reload/switch is in flight)
	void SelectPreview(const std::string& name);
	std::vector<std::string> Names() const;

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
	//A set with its textures decoded and packed (no OpenGL), ready to Install
	struct Loaded;
	static std::shared_ptr<Loaded> Load(materialsets::Set set, std::shared_ptr<std::atomic<bool>> cancel = nullptr);
	//Reads a set now and starts decoding it, the active one too (SwitchSet, ReloadSet)
	bool StartLoad(const std::string& setId, std::string& error);
	void CancelPendingJobs();
	//GL thread: new arrays from the decoded set, the old ones deleted, the list replaced
	void Install(Loaded& loaded);

	std::vector<TerrainMaterial> materials;
	std::string texturesRoot;		//Initialize texturesDir
	std::string textureFolder;		//folder of the material folders of the active set
	std::string activeSet;
	int fallback = 0;
	uint64_t listVersion = 0;
	GLuint albedoArray = 0, detailArray = 0, blockBuffer = 0;
	int layerSize = 0;
	//Sets being decoded: only the job of the last request (wanted) is installed, older ones are dropped when they finish
	struct Job {
		uint64_t ticket = 0;
		std::shared_ptr<std::atomic<bool>> cancel;
		std::future<std::shared_ptr<Loaded>> result;
	};
	std::vector<Job> jobs;
	uint64_t nextTicket = 0, wanted = 0;
	std::string pendingSet;
	std::string pendingPreview;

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
