#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "glm/glm.hpp"

//Meshes of vegetation and rock models: glTF loading, levels of detail and their cache on disk. No OpenGL here.
//Models are in metres, as in glTF; the base of a model (where it stands) is moved to the origin, y up.
//One file may hold several variants of a model side by side (Poly Haven does that); each becomes its own variant.
namespace vegetation
{
	struct Vertex {
		glm::vec3 position = glm::vec3(0.0f);
		glm::vec3 normal = glm::vec3(0.0f, 1.0f, 0.0f);
		glm::vec2 uv = glm::vec2(0.0f);
	};

	//Material of a model; texture paths are relative to the folder of the model file, empty = none. Images stored inside the file
	//(a data URI, a buffer view of a .glb) are written once to ptg_textures/<folder name>_image<n>.<png|jpg> next to it and named so
	struct Material {
		std::string name{};
		std::string albedo{}, normal{}, arm{}, alpha{};	//arm = ambient occlusion, roughness, metalness in R, G, B (glTF)
		glm::vec4 baseColor = glm::vec4(1.0f);			//glTF baseColorFactor (linear RGBA), multiplies the albedo map (white without one)
		bool alphaTest = false;		//cut out where the alpha map is below one half
		bool foliage = false;		//simplified by dropping cards instead of collapsing edges
	};

	//Geometry of one material, before levels of detail
	struct SourcePart {
		int material = 0;
		std::vector<Vertex> vertices{};
		std::vector<uint32_t> indices{};
	};
	//One variant of a model; parts index the material list of the file
	struct SourceModel {
		std::vector<SourcePart> parts{};	//at most one per material
		size_t TriangleCount() const;
	};

	//A range of ModelMesh::indices drawn with one material
	struct Part {
		int material = 0;
		uint32_t firstIndex = 0;
		uint32_t indexCount = 0;
	};
	struct Lod {
		std::vector<Part> parts{};
		uint32_t triangles = 0;
	};
	struct Variant {
		std::vector<Lod> lods{};			//nearest first
		glm::vec3 boundsMin = glm::vec3(0.0f), boundsMax = glm::vec3(0.0f);
		size_t sourceTriangles = 0;		//triangles of the variant as loaded
		float sinkPerSlope = 0.0f;		//SinkPerSlope of the source variant, metres
	};
	//All levels of detail of all variants of a model in one vertex and index array (indices are absolute)
	struct ModelMesh {
		std::vector<Vertex> vertices{};
		std::vector<uint32_t> indices{};
		std::vector<Material> materials{};
		std::vector<Variant> variants{};
	};

	//Material names treated as foliage when the material is not alpha-tested: leaf, leaves, twig, needle (any case)
	bool IsFoliageName(const std::string& name);

	//glTF files whose scene lists nodes that have a parent (UniGLTF / Kenney kits) break the rule that a scene lists root nodes,
	//and cgltf refuses them; replaces scene nodes with their roots (each root once, in order) in bytes (.gltf text or .glb)
	//@return false if the file has no such scene or cannot be read
	bool RepairSceneRoots(std::vector<char>& bytes);

	//Loads all triangle primitives of a glTF file (with its buffers), transformed by their nodes and merged per material.
	//Every root node of the scene with its children is one variant, unless its footprint (XZ) overlaps another one's:
	//then they are pieces of one model and stay together. Normals are computed where the file has none
	//@return false and error if the file cannot be read
	bool LoadGltf(const std::filesystem::path& file, std::vector<Material>& materials, std::vector<SourceModel>& variants, std::string& error);

	//Cylindrical texture coordinates for vertices [firstVertex, end) of part used by triangles [firstIndex, end) of its indices,
	//for primitives without TEXCOORD_0 (a trunk mapped by the generated coordinates of the modelling tool): the axis follows
	//the middle of the vertices at each height (a leaning trunk), u = angle around it (a whole number of tiles), v = height plus the
	//distance beyond the usual radius at that height (roots spreading out), both in tiles of tileMetres. Vertices on the seam of
	//triangles that cross it are copied with u one turn further, so no triangle spans the whole texture
	constexpr float barkTileMetres = 1.0f;
	void CylinderUvs(SourcePart& part, size_t firstVertex, size_t firstIndex, float tileMetres = barkTileMetres);

	//Moves the model so it stands on the origin: lowest point at y = 0, the middle of its lowest part (trunk) at x = z = 0
	void MoveBaseToOrigin(SourceModel& model);
	//Multiplies every position by scale (uniform, so normals stay)
	void ScaleModel(SourceModel& model, float scale);

	//How far (metres) a model standing on its axis (x = z = 0) must sink per unit of slope (rise over run) so that its base shows no gap
	//on a slope that it would not show on flat ground: ground r metres downhill lies r * slope lower, so the sink is slope times the largest
	//horizontal distance from the axis over the vertices in the lowest sinkPart of the model (roots, the bottom of a rock; branches higher
	//up are left out), whichever way it is turned. Linear in the slope, so it holds on any slope
	float SinkPerSlope(const SourceModel& model);
	constexpr float sinkPart = 0.1f;
	//Variant::sinkPerSlope of each variant, for the placement (vegetation::ModelInfo::sinkPerSlope)
	std::vector<float> SinksOf(const std::vector<Variant>& variants);

	//Simplified copy of a surface (trunk, branches, rock) with about targetTriangles triangles, by collapsing edges.
	//A surface of many pieces (branches) first loses its smallest pieces until the rest can get close to the target;
	//a surface of a few pieces (rock, trunk) falls back to vertex clustering instead. A part already under the target is copied
	void SimplifySurface(const SourcePart& part, size_t targetTriangles, std::vector<Vertex>& vertices, std::vector<uint32_t>& indices);
	//Simplified copy of foliage with about targetTriangles triangles: keeps a part of its connected pieces (leaf cards, twigs),
	//picked evenly, and enlarges each kept piece around its centre so they cover about the same area as all of them did
	void SimplifyCards(const SourcePart& part, size_t targetTriangles, std::vector<Vertex>& vertices, std::vector<uint32_t>& indices);

	//Levels of detail of every variant with about these numbers of triangles (nearest first). Foliage gets at least
	//foliageShare of a level (it shapes the outline of a tree), each part a share proportional to its triangles within its kind;
	//a level never has more triangles in a part than the level before
	ModelMesh BuildLods(const std::vector<Material>& materials, const std::vector<SourceModel>& variants, const std::vector<uint32_t>& targetTriangles);
	constexpr float foliageShare = 0.6f;

	//Key of the cache of a model: the names, sizes and times of the .gltf, .glb and .bin files in its folder, the targets of its levels
	//and its scale, so any change rebuilds it
	uint64_t CacheKey(const std::filesystem::path& folder, const std::vector<uint32_t>& targets, float scale = 1.0f);
	//Cache of a ModelMesh on disk. key identifies the source and the settings it was built with
	bool SaveCache(const std::filesystem::path& file, const ModelMesh& mesh, uint64_t key);
	//@return false if the file is missing, damaged, of another format version or built for another key
	bool LoadCache(const std::filesystem::path& file, ModelMesh& mesh, uint64_t key);

	//The levels of detail of a model file: from its cache (CacheKey of the file's folder, targets and scale), else LoadGltf, ScaleModel,
	//MoveBaseToOrigin and BuildLods, then saved to the cache when writeCache. Empty targets = one level as large as the largest variant
	//(the source mesh); an empty cache path = no cache
	//@param fromCache - true if the cache was read
	//@return false and error if the file cannot be read
	bool LoadOrBuild(const std::filesystem::path& source, const std::filesystem::path& cache, const std::vector<uint32_t>& targets, float scale,
		ModelMesh& mesh, bool& fromCache, std::string& error, bool writeCache = true);
}
