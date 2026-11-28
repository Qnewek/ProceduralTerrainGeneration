#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include "glm/glm.hpp"

#include "AsyncRead.h"
#include "Frustum.h"
#include "GpuHeightGenerator.h"
#include "GpuSurfacePass.h"
#include "Grid.h"
#include "TerrainView.h"

//Endless terrain around the camera ("Infinite generation") as a quadtree of chunks with levels of detail.
//A chunk of level L covers chunkSize * 2^L map texels with the same textureSize^2 textures, so it samples every 2^L-th
//position; samples lie on integer positions, so where levels meet they are equal. A chunk closer to the camera than
//lodDistance times its size is drawn as its four children, but only once all four exist, so the view has no holes.
//Missing and outdated chunks are generated a few per frame, those in the view frustum first, then nearest first; only chunks
//in the frustum are drawn. Chunks out of range stay cached up to a limit.
//Map position p (in texels) lies at world XZ mapOrigin + p * worldUnitsPerTexel. mapOrigin puts the world over a finite map
//of the size given to AlignWithMap, so switching modes keeps the terrain in place. Only for the thread owning the GL context.
class ChunkWorld
{
public:
	//Texels along a side of a chunk. The textures have one more texel on every side (apron), so normals are
	//continuous across borders of chunks of the same level; neighbouring chunks share the texels on their common edge
	static constexpr int chunkSize = 128;
	static constexpr int textureSize = chunkSize + 3;
	//Chunks generated per frame at most; a chunk with biomes takes about 0.1 ms of GPU time
	static constexpr int maxChunksPerFrame = 16;
	//Coarsest level: a chunk of it spans chunkSize * 2^maxLevel texels
	static constexpr int maxLevel = 10;

	//Fills the maps of one chunk, textureSize x textureSize texels
	//@param area - map positions of the texels and the island size, for GpuHeightGenerator
	//@param height - GL_R32F
	//@param colors, ids, splat - GpuHeightGenerator::colorFormat, GL_R32I and the splat map (GpuHeightGenerator::GenerateBiomes), nullptr while biomes are off
	using GenerateFn = std::function<void(const MapArea& area, TextureClass& height, TextureClass* colors, TextureClass* ids, TextureClass* splat)>;

	bool Initialize();
	//Rebuilds the shaders from their source files and regenerates the chunks
	bool ReloadShader();

	//Every chunk has to be generated again; old contents stay shown until replaced.
	//Starts measuring how long the view takes to show the change
	void Invalidate();
	//Biome maps are generated only while enabled; a change invalidates the chunks
	void SetBiomes(bool enabled);
	//Puts map texel (0, 0) where TerrainView draws it for a map of this size, and makes islands fill that size;
	//a change invalidates the chunks
	void AlignWithMap(int width, int height);

	//Map texels [min, max) of a rectangle
	struct TexelRect {
		glm::ivec2 min = glm::ivec2(0), max = glm::ivec2(0);
		bool operator==(const TexelRect& other) const { return min == other.min && max == other.max; }
	};
	//Limits the world to a rectangle (the partial map, whose plants, grass and shadows come from these chunks): chunks wholly outside
	//it are neither generated nor ground chunks. Users of the ground chunks clip to it themselves. none = the infinite world
	void SetBounds(std::optional<TexelRect> rect) { bounds = rect; }
	const std::optional<TexelRect>& GetBounds() const { return bounds; }

	//Where the world is seen from; all in world units before modelScale
	struct View {
		glm::vec2 center = glm::vec2(0.0f);	//camera XZ
		float radius = 0.0f;				//view distance
		float heightScale = 1.0f;			//bounds the height of the chunks for the frustum test
		std::optional<Frustum> frustum;		//none = everything in range is in view (2D map)
	};
	//View of the camera as drawn with these settings
	static View ViewFrom(const Camera& camera, const TerrainRenderSettings& settings);

	//Picks the chunks to draw and frees cached chunks over the limit. Call every frame before GenerateNext and Draw
	//@return number of chunks waiting for generation
	int Plan(const View& view);
	//Generates up to maxChunksPerFrame of the chunks picked by Plan, nearest first, with their surface maps.
	//They are drawn from the next Plan on, when a whole set of children can replace its parent
	void GenerateNext(const GenerateFn& generate);

	void Draw(Renderer& renderer, Camera& camera, LightSource& light, const TerrainRenderSettings& settings);
	//Depth pass of a shadow cascade: the chunks in range (not only the visible ones: terrain behind the camera casts shadows into view)
	//inside the sun view, with a depth-only program (the position of the terrain shader, no maps of the surface)
	//@param block - ShadowMap::CascadeBlock; @param sunViewProjection - its projection * view
	void DrawShadow(Renderer& renderer, const FrameUniforms::Block& block, const glm::mat4& sunViewProjection, const TerrainRenderSettings& settings);

	//Id of the biome at a world position (XZ before modelScale), -1 if not generated yet.
	//Reads the finest chunk there, which is the one under the camera; copies its ids from the GPU when it changes
	int BiomeAt(glm::vec2 position);

	//A chunk of the ground: a leaf of the quadtree in range at the last Plan (drawn if in the frustum), with its maps.
	//The ground chunks never overlap and together cover the range
	struct GroundChunk {
		uint64_t key = 0;						//Key(level, coord)
		int level = 0;
		glm::ivec2 coord = glm::ivec2(0);		//in chunks of its level; its first map texel is coord * chunkSize * 2^level
		uint64_t generation = 0;				//changes whenever the chunk is generated again
		const TextureClass* height = nullptr;
		const TextureClass* surface = nullptr;
		const TextureClass* ids = nullptr;		//nullptr while biomes are off
		const TextureClass* splat = nullptr;	//material shares (as ids)
		const TextureClass* heightRange = nullptr;	//1 x 1 GL_RG32F: lowest and highest value of height (margin included)
		float distance = 0.0f;					//from the camera of the last Plan, XZ in world units
	};
	//Ground chunks of level at most coarsest within maxDistance of the camera of the last Plan, nearest first
	std::vector<GroundChunk> GroundChunks(int coarsest, float maxDistance) const;
	//Key of a chunk: level and coordinates in one number
	static uint64_t Key(int level, glm::ivec2 coord);
	//World XZ (before modelScale) of map texel (0, 0)
	glm::vec2 GetMapOrigin() const { return mapOrigin; }
	//Area framed by the 2D map (XZ, world units before modelScale): the planned range around the camera
	glm::vec2 FlatViewMin() const { return lastCenter - lastRadius; }
	glm::vec2 FlatViewMax() const { return lastCenter + lastRadius; }

	//Chunks drawn: in range and in the frustum
	int GetVisibleCount() const { return static_cast<int>(visible.size()); }
	//Chunks that would be drawn without the frustum test
	int GetInRangeCount() const { return inRange; }
	int GetCachedCount() const { return static_cast<int>(chunks.size()); }
	int GetPendingCount() const { return static_cast<int>(pending.size()); }
	//Coarsest level among the chunks drawn
	int GetCoarsestLevel() const { return coarsestLevel; }
	//Part of the view has nothing to draw: a chunk in view has neither its own maps nor a generated replacement
	bool HasHoleInView() const { return holeInView; }

private:
	//Level of detail settings and the time from the last change (Invalidate) until every chunk drawn showed it, and until no chunk
	//in view waited (full detail): RenderPanels::ChunkWorldSettings / ChunkWorldUpdateTimes
	friend struct RenderPanels;

	struct Chunk {
		int level = 0;
		glm::ivec2 coord = glm::ivec2(0);	//in chunks of its level
		std::unique_ptr<TextureClass> height, surface, colors, ids, splat;
		std::unique_ptr<TextureClass> heightRange;	//GroundChunk::heightRange
		uint64_t version = 0;		//worldVersion it was generated for; 0 = never generated
		uint64_t generation = 0;	//unique number of its last generation
		uint64_t lastSeen = 0;		//frame of the last Plan that visited it
	};
	struct PendingChunk {
		int level;
		glm::ivec2 coord;
		float distance;
		//Order of generation: 0 = leaves a hole in view, 1 = a hole out of view, 2 = in view, 3 = out of view
		int rank;
	};

	//Size of a chunk of a level in world units
	static float NodeSize(int level);
	Chunk* Find(int level, glm::ivec2 coord);
	//Visits a chunk within radius: draws it, or its children if they should and can replace it, and requests what is missing
	//@param local - camera relative to map texel (0, 0)
	void Select(int level, glm::ivec2 coord, glm::vec2 local, const View& view);
	//Whether the chunk can be seen; the box spans all heights a map can have
	bool InView(int level, glm::ivec2 coord, const View& view) const;
	//Whether the chunk has texels inside the bounds (always without bounds)
	bool InBounds(int level, glm::ivec2 coord) const;
	//Draws chunks with program after its frame uniforms are set
	//@param depthOnly - program is depthShader: only the height maps are bound
	void DrawChunks(Shader& program, const std::vector<Chunk*>& list, const TerrainRenderSettings& settings, bool depthOnly);
	//Lowest and highest height of a generated chunk into its heightRange (height_range_compute.shader)
	void UpdateHeightRange(Chunk& chunk);
	//Existing chunk, or a new one with textures of a freed chunk if there is one
	Chunk& Obtain(int level, glm::ivec2 coord);
	void AllocateTextures(Chunk& chunk);
	//Called by Plan: finishes the measurement of the last change when the view shows it
	void MeasureChange();
	void BuildMesh();

	std::unordered_map<uint64_t, Chunk> chunks;
	//Textures of freed chunks, reused for new ones
	std::vector<Chunk> spare;
	//Chunks to draw (pointers stay valid: removing chunks happens only in Plan, before this is filled)
	std::vector<Chunk*> visible;
	//Chunks in range that would be drawn without the frustum test (the leaves of the quadtree)
	std::vector<Chunk*> leaves;
	std::vector<Chunk*> shadowCasters;
	std::vector<PendingChunk> pending;
	size_t visited = 0;
	int inRange = 0;
	bool holeInView = false;

	//Measuring a change: time of the last Invalidate, results (negative = not yet)
	std::chrono::steady_clock::time_point changeTime;
	bool measuringChange = false;
	double updateMs = -1.0, fullDetailMs = -1.0;	//from the last change until the view shows it / until full detail
	int measuredChanges = 0;
	int coarsestLevel = 0;

	//A chunk closer to the camera than this many of its sizes is replaced by its children
	float lodDistance = 3.0f;

	uint64_t worldVersion = 1, generationCounter = 0, frame = 0;
	bool biomes = false;
	glm::ivec2 alignedSize = glm::ivec2(0);
	glm::vec2 mapOrigin = glm::vec2(0.0f);
	std::optional<TexelRect> bounds;
	glm::vec2 lastCenter = glm::vec2(0.0f);
	float lastRadius = 0.0f;
	//Distance up to which the last Plan visited chunks, a little past the view distance
	float planRadius = 0.0f;

	//Copy of the biome ids of one chunk on the CPU (updated asynchronously via biomeRead)
	BiomeMap biomeCopy;
	uint64_t biomeCopyKey = 0, biomeCopyGeneration = 0;
	AsyncRead biomeRead;
	uint64_t biomeReadKey = 0, biomeReadGeneration = 0;
	int lastBiomeId = -1;

	GpuSurfacePass surfacePass;
	FrameUniforms frameUniforms;
	std::unique_ptr<Shader> shader;
	//Shadow cascades: the terrain shader's vertex and tessellation control stages, a TES computing only the position, an empty FS
	std::unique_ptr<Shader> depthShader;
	std::unique_ptr<Shader> rangeShader;
	//Bound as biome colors for chunks without them, e.g. right after biomes were turned on
	std::unique_ptr<TextureClass> noBiomes;
	//Patch grid of a level 0 chunk in its own coordinates, with skirts along the borders; Draw scales and moves it
	VertexBufferLayout layout;
	std::unique_ptr<VertexArray> vao;
	std::unique_ptr<VertexBuffer> vertexBuffer;
	int patchCount = 0;
};
