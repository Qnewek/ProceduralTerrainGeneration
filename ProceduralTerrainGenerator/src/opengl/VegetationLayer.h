#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <GL/glew.h>
#include "glm/glm.hpp"

#include "AsyncRead.h"
#include "ChunkWorld.h"
#include "GenerationJob.h"
#include "RangeAllocator.h"
#include "VegetationExport.h"
#include "VegetationPlacement.h"

class Camera;
class LightSource;
class Shader;
class VegetationModels;
struct TerrainRenderSettings;

//Vegetation and rocks standing on the infinite world, or on the partial map when the chunks have bounds (ChunkWorld::SetBounds:
//plants outside them are dropped). Every ground chunk (leaf of the chunk quadtree in range) gets its instances
//once: maps read back from the GPU, vegetation::PlaceChunk; chunks of full detail get all layers, coarser ones (far away) only trees,
//which are impostors there. The instances of a chunk stay on the GPU in one buffer, sorted by blocks of 128 m in Morton order, so a part
//of a coarser chunk can stand in for finer chunks not placed yet. Every frame a compute shader (cull_compute.shader) culls the instances
//of the chunks in view by frustum and distance, picks their level of detail and sorts them into groups (model, variant, level),
//and every model is drawn with indirect multi-draws. Only for the thread owning the GL context.
class VegetationLayer
{
public:
	VegetationLayer();
	~VegetationLayer();
	VegetationLayer(const VegetationLayer&) = delete;
	VegetationLayer& operator=(const VegetationLayer&) = delete;

	//What placement needs of the world, besides the chunks
	struct World {
		const std::vector<biome::Biome>* biomes = nullptr;	//biome table, id = index; nullptr while biomes are off (no vegetation)
		float waterHeight = 0.0f;
		float heightScale = 1.0f;
		uint32_t seed = 0;
		//Rivers and lakes nothing stands in; immutable, shared with the placement threads; nullptr = none
		std::shared_ptr<const hydrology::Network> rivers;
	};

	//Places instances on new and regenerated ground chunks and forgets the others. The maps of a few chunks per frame are read back
	//(it waits for the GPU); placing runs on worker threads and the results are installed by later Updates
	//@param models - nullptr = no vegetation
	void Update(const ChunkWorld& chunks, const VegetationModels* models, const World& world);
	void Draw(Camera& camera, const LightSource& light, const TerrainRenderSettings& settings, VegetationModels* models);
	//Shadows: culls the plants to the sun view of a cascade (simpler levels of detail than the camera); false = nothing to draw.
	//Then DrawShadow into that cascade. Before Draw, which culls for the camera into the same buffers
	bool CullShadows(Camera& camera, const glm::mat4& sunViewProjection, const TerrainRenderSettings& settings, VegetationModels* models);
	void DrawShadow(const FrameUniforms::Block& block, Camera& camera, const TerrainRenderSettings& settings, VegetationModels& models);
	//A set of plants besides the chunks (the eroded copy of the partial map), XZ in world units before modelScale: replaces the previous set.
	//Culled, drawn and shadowed with the plants of the chunks; kept by Update and ForgetChunks, dropped once the model list is not the one
	//it was placed with
	//@param listVersion - VegetationModels::ListVersion of the models the instances name (when the placement started)
	void SetExtraInstances(const std::vector<vegetation::Instance>& instances, uint64_t listVersion);
	//World units of a side of the squares the extra set is culled by; a set already in vegetation::SortIntoSquares order of these is not sorted again
	static float ExtraSquare();
	void ClearExtraInstances();
	bool HasExtraInstances() const { return extraCount > 0; }
	size_t ExtraCount() const { return extraCount; }
	//Drops the plants of the chunks (not the extra set): the partial map shown without its details
	void ForgetChunks();
	//World units of one metre of the models and of the distances (TerrainGen: vegetation::unitsPerMetre; a map of real pixels:
	//TerrainView::worldUnitsPerTexel / pixel size). Culling and levels of detail only; the chunks are placed at vegetation::unitsPerMetre
	void SetUnitsPerMetre(float units) { unitsPerMetre = units; }
	//Draws as another layer does: its detail distance, impostors and distances (not its plants or statistics)
	void CopyViewSettings(const VegetationLayer& from)
	{
		detailScale = from.detailScale;
		impostors = from.impostors;
		std::copy(std::begin(from.ranges), std::end(from.ranges), std::begin(ranges));
	}
	float GetUnitsPerMetre() const { return unitsPerMetre; }
	//The detail distances as the camera uses them (scaled by "Detail distance", within the range), for the engine importers of the export pack
	vegexport::LodRanges LodRanges() const;
	bool ReloadShader();

	//Multiplies the density of every plant (the Density slider); a change places everything again
	void SetDensity(float value) { density = value; }
	float GetDensity() const { return density; }
	//Distance in metres up to which trees are placed and drawn (the Range of trees)
	void SetTreeRange(float metres) { ranges[static_cast<int>(vegetation::Layer::TREES)].max = metres; }
	//Off = LOD 2 instead of impostors, for comparing them
	void SetImpostors(bool on) { impostors = on; }
	//Instances placed on all chunks
	size_t PlacedCount() const;
	//Ground chunks placed with older settings or not at all (also those being placed), at the last Update
	int UnplacedCount() const { return unplaced; }
	//Drawn by the frame before the last Draw (counts come back from the GPU a frame late)
	int DrawnInstances() const { return drawnInstances; }
	uint64_t DrawnTriangles() const { return drawnTriangles; }
	//Grows with every change of what placement depends on (density, models, plants, water, seed, rivers, bounds)
	uint64_t SettingsVersion() const { return settingsVersion; }
	//@param lod - 0 to 2, or impostorLod
	int DrawnInLod(int lod) const { return drawnPerLod[lod]; }
	static constexpr int impostorLod = 3;
	double LastPlacementMs() const { return placementMs; }

	//Chunks whose maps are read back per frame at most, and chunks being placed on worker threads at most
	static constexpr int maxPlacementsPerFrame = 4;
	static constexpr int maxPlacingJobs = 8;

private:
	//Settings and statistics in the Vegetation tab (RenderPanels::VegetationSettings), and how the plants are drawn (detail distances,
	//impostors) and what was drawn (RenderPanels::VegetationViewSettings, also for the extra set alone in Imported map)
	friend struct RenderPanels;

	//Fills the draw commands and instances of the plants in the frustum of viewProjection (world space after modelScale), levels of detail by
	//the distance from eye (before modelScale) times lodScale; smallRange > 0 = metres up to which layers other than trees are drawn;
	//stats = copy the counts for the statistics. false = nothing in view
	bool Cull(const glm::vec3& eye, const glm::mat4& viewProjection, const TerrainRenderSettings& settings, float lodScale, float smallRange, bool stats);
	//Draws what Cull left; eye turns the impostors
	void DrawCulled(const FrameUniforms::Block& frame, const glm::vec3& eye, const TerrainRenderSettings& settings, VegetationModels& models, bool wireFrame);

	struct ChunkInstances {
		uint64_t generation = 0;
		//Placed with older settings: drawn until placed again, so a change does not make the vegetation blink out
		bool stale = false;
		int level = 0;
		glm::ivec2 coord = glm::ivec2(0);
		//Range in the placed buffer, and the start of every block of chunkSize texels in it, by Morton index ((2^level)^2 + 1 entries)
		uint32_t offset = 0, count = 0;
		std::vector<uint32_t> blockStarts;
	};
	//Instances [first, first + count) of the placed buffer to look at this frame, with the box of the area they stand on
	struct DrawRange {
		uint32_t first = 0, count = 0;
		glm::vec2 areaMin = glm::vec2(0.0f), areaMax = glm::vec2(0.0f);	//world XZ
	};
	//Per layer of vegetation::Layer, in metres; impostors only for models that have them (trees), others keep LOD 2 to the range
	struct LayerRange {
		float lod1 = 0.0f, lod2 = 0.0f, impostor = 0.0f, max = 0.0f;
	};
	//A GL buffer grown as needed (contents are not kept)
	struct Buffer {
		GLuint id = 0;
		size_t bytes = 0;
		void Reserve(size_t needed, GLenum usage = GL_DYNAMIC_COPY);
	};

	//Instances of a chunk made by a worker, sorted by blocks
	struct PlacementResult {
		std::vector<vegetation::Instance> instances;
		std::vector<uint32_t> blockStarts;
		double ms = 0.0;
	};
	//A chunk being placed on a worker thread
	struct Placing {
		uint64_t key = 0, generation = 0, settingsVersion = 0;
		int level = 0;
		glm::ivec2 coord = glm::ivec2(0);
		std::unique_ptr<GenerationJob<PlacementResult>> job;
	};

	//A chunk waiting on asynchronous GPU->CPU PBO readbacks before placement starts
	struct PendingRead {
		uint64_t key = 0, generation = 0, settingsVersion = 0;
		int level = 0;
		glm::ivec2 coord = glm::ivec2(0);
		glm::vec2 mapOrigin = glm::vec2(0.0f);
		float waterHeight = 0.0f, heightScale = 1.0f, density = 1.0f;
		uint32_t seed = 0;
		std::vector<std::vector<biome::Plant>> plants;
		std::vector<vegetation::ModelInfo> infos;
		std::shared_ptr<const hydrology::Network> rivers;
		std::optional<ChunkWorld::TexelRect> bounds;
		AsyncRead heightRead, surfaceRead, idsRead;
	};
	//Reads the maps of a ground chunk asynchronously (or starts an empty job without biomes)
	void StartPlacement(const ChunkWorld& chunks, const ChunkWorld::GroundChunk& ground, const World& world);
	//Moves a finished readback onto a worker thread
	void LaunchPlacementJob(PendingRead& read);
	//Moves the instances of a finished placement to the GPU
	void Install(const Placing& placing, PlacementResult& result);
	//Gives the range of a chunk back
	void Release(ChunkInstances& chunk);
	//Range of the placed buffer for count instances, growing the buffer (and copying it) when it is full
	uint32_t Allocate(uint32_t count);
	//Tables of the culling (groups, commands, bounds) for the models ready now
	void BuildTables(const VegetationModels& models);
	//BuildTables when ready models or baked impostors changed
	void EnsureTables(const VegetationModels& models);
	//Drops every placed instance (chunks, extra set, running placements) when the model list was replaced (VegetationModels::ListVersion)
	void DropOldList(const VegetationModels& models);
	//Instances to draw: every ground chunk's own, or the part of a placed coarser chunk over it, or its placed finer chunks
	void CollectRanges(const ChunkWorld& chunks);
	void DestroyStatsRing();
	void PollStatsRing();

	std::unordered_map<uint64_t, ChunkInstances> placed;
	std::vector<Placing> placing;
	std::vector<std::unique_ptr<PendingRead>> pendingReads, freeReads;
	//Changes with every change of the placement settings; a placement started with an older one is installed as stale
	uint64_t settingsVersion = 0;
	std::vector<ChunkWorld::GroundChunk> ground;
	std::vector<DrawRange> drawRanges;
	//The extra set: one range of the placed buffer, sorted into squares of a chunk of level 0, one DrawRange per square that has plants
	uint32_t extraOffset = 0, extraCount = 0;
	uint64_t extraListVersion = 0;		//model list the extra set names
	std::vector<DrawRange> extraRanges;
	//Settings the placed instances were made with; a change places everything again
	std::vector<std::vector<biome::Plant>> placedPlants;
	float placedWater = 0.0f, placedDensity = 0.0f;
	uint32_t placedSeed = 0;
	std::shared_ptr<const hydrology::Network> placedRivers;
	std::optional<ChunkWorld::TexelRect> placedBounds;		//of the chunks (partial map)
	int placedReadyModels = -1;
	//Model list the instances name (VegetationModels::ListVersion), and the settingsVersion from which placements are of that list
	uint64_t placedListVersion = 0;
	uint64_t dropBefore = 0;

	bool enabled = true;
	bool impostors = true;
	bool shadows = true;		//plants cast sun shadows (ShadowMap)
	static constexpr float shadowDetail = 0.3f;	//detail distances of the shadow casters, times detailScale
	static constexpr float shadowSmallRange = 30.0f;	//metres up to which shrubs and rocks cast shadows
	float density = 1.0f;
	float unitsPerMetre = vegetation::unitsPerMetre;
	//Multiplies the distances of the levels of detail and impostors of every layer (not the ranges)
	float detailScale = 1.0f;
	LayerRange ranges[vegetation::layerCount] = { { 40.0f, 100.0f, 150.0f, 3000.0f }, { 15.0f, 40.0f, 120.0f, 120.0f }, { 20.0f, 60.0f, 200.0f, 200.0f } };

	//All placed instances (VegetationModels::GpuInstance), ranges handed out per chunk
	GLuint placedBuffer = 0;
	RangeAllocator allocator;
	//Per frame: ranges, classification and the culled instances in groups
	Buffer rangesBuffer, classifiedBuffer, drawnBuffer;
	//Seven storage blocks of cull_compute.shader (8 guaranteed), so small tables share buffers:
	//groupsBuffer = per group counts, then per group offsets; tablesBuffer = models, variants (float bits), the groups of the mesh
	//commands, the groups of the impostor commands (from tablesVariantsAt, ...MeshGroupsAt, ...ImpostorGroupsAt, in uints);
	//commandsBuffer = mesh commands (5 uints), then impostor commands (4 uints) from commandsImpostorsAt uints.
	//3-slot fenced ring for statistics (copies of the counts)
	static constexpr int statsSlots = 3;
	struct StatsSlot {
		GLuint buffer = 0;
		GLsync fence = nullptr;
		int groups = 0;
	};
	GLuint groupsBuffer = 0, tablesBuffer = 0, commandsBuffer = 0;
	int tablesVariantsAt = 0, tablesMeshGroupsAt = 0, tablesImpostorGroupsAt = 0, commandsImpostorsAt = 0;
	StatsSlot statsRing[statsSlots] = {};
	int statsWrite = 0;
	std::unique_ptr<Shader> cullShader;
	int tablesReadyModels = -1;
	uint64_t tablesVersion = 0;
	//The models as placement knows them (name, variants of ready ones, layer), made with the tables
	std::vector<vegetation::ModelInfo> modelInfos;
	int groupCount = 0, meshCommandCount = 0, impostorCommandCount = 0;
	std::vector<int> meshCommandFirst, impostorCommandFirst;	//per model, -1 = none
	std::vector<uint64_t> groupTriangles;
	std::vector<int> groupLod;

	//Last frame
	int drawnInstances = 0;
	uint64_t drawnTriangles = 0;
	int drawnPerLod[4] = {};	//LOD 0 - 2 and impostors
	double placementMs = 0.0;
	int unplaced = 0;
};
