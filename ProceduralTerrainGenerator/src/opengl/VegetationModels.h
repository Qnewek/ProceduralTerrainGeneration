#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <GL/glew.h>

#include "FrameUniforms.h"
#include "ModelSets.h"
#include "Shader.h"
#include "VegetationExport.h"
#include "VegetationMesh.h"

class Camera;
class LightSource;

//Vegetation and rock models of the active model set (modelsets: the default set is res/vegetation/vegetation_models.json), ready to
//draw with instancing. The set can be switched at runtime (SwitchSet): the list is replaced and ListVersion grows, so whoever keeps
//model indices (placed instances) drops them. Loading runs on worker threads from a queue of jobs (copies of what a model needs):
//a model comes from its cache in res/vegetation/cache/ or from its glTF file (default set: downloaded by tools/fetch_models.py),
//whose levels of detail are then built and cached. Update installs finished models of the current list on the GL thread.
//Each model has one vertex and index buffer with all its levels and one pair of textures per material:
//	albedo: RGB = albedo, A = alpha (255 without an alpha map)
//	detail: RG = normal XY (OpenGL convention), B = roughness, A = ambient occlusion
class VegetationModels
{
public:
	enum class State { MISSING, LOADING, READY, FAILED };

	//A draw of the indices of one part; instanceCount and baseInstance come from the culling (VegetationLayer)
	struct MeshCommand {
		uint32_t indexCount = 0;
		uint32_t firstIndex = 0;
		int variant = 0;
		int lod = 0;
	};

	struct Model {
		std::string name;
		std::string asset;
		std::string kind;
		std::vector<uint32_t> lodTargets;
		float scale = 1.0f;						//modelsets::Entry::scale
		std::vector<std::string> aliases;		//names of models of other sets it stands in for (modelsets::StandInAliases)
		std::string exportAsset;				//name of its file in the export pack (modelsets::ExportAsset)
		std::filesystem::path source, cache;	//glTF file and cache of its levels (modelsets::SourceFile / CacheFile)
		State state = State::LOADING;
		std::string error;
		//Of the mesh, without its vertices and indices (they live in the buffers)
		std::vector<vegetation::Variant> variants;
		std::vector<vegetation::Material> materials;
		bool fromCache = false;
		double loadMs = 0.0;
		GLuint vao = 0, vertexBuffer = 0, indexBuffer = 0;
		std::vector<GLuint> albedo, detail;		//per material
		//Impostor atlases of trees (kind "tree"), GL_TEXTURE_2D_ARRAY with one layer per variant; 0 = none (see BakeImpostors)
		GLuint impostorAlbedo = 0, impostorNormal = 0;
		//Indirect drawing of the meshes: one command per part of every (variant, level), ordered by material (MeshCommand)
		std::vector<MeshCommand> commands;
		std::vector<int> commandMaterial;		//material of each command
		//Commands of each material: [first, first + count) of commands; materials without parts are left out
		struct MaterialRun { int material = 0; int first = 0; int count = 0; };
		std::vector<MaterialRun> runs;
	};
	//Instance as the shaders read it (vertex attributes with divisor 1): (x, height, z, world units per metre), (yaw, variant, model, layer)
	struct GpuInstance {
		glm::vec4 positionScale;
		glm::vec4 data;
	};

	//Defined where Loaded and Preview are complete
	VegetationModels();
	~VegetationModels();
	VegetationModels(const VegetationModels&) = delete;
	VegetationModels& operator=(const VegetationModels&) = delete;

	//Reads the model list of a set and starts loading in the background; a set that cannot be read falls back to the default set
	//@param resourceDir - res/vegetation (with vegetation_models.json, models/, sets/ and cache/)
	//@return false if no list can be read
	bool Initialize(const std::string& resourceDir, const std::string& setId = modelsets::defaultId);
	//Replaces the list by the models of another set (GL thread): the models of the old list are released and the new ones load
	//@return true if the set is active (also when it already was); false if it cannot be read (the active set stays)
	bool SwitchSet(const std::string& setId, std::string& error);
	//Reads the active set again (a model was added to it) and replaces the list like SwitchSet
	bool ReloadSet(std::string& error);
	const std::string& ActiveSet() const { return activeSet; }
	//res/vegetation as given to Initialize
	const std::string& ResourceDir() const { return resourceDir; }
	//Shows the model of that name in the preview of the Vegetation tab; nothing if the list has none
	void SelectPreview(const std::string& name);
	//Sets in res/vegetation (modelsets::ListSets), read when called
	std::vector<std::string> SetIds() const;
	//Grows with every new list (Initialize, SwitchSet): model indices of an older list are invalid
	uint64_t ListVersion() const { return listVersion; }
	//glTF file of a model (it may be missing)
	std::filesystem::path SourceFile(const Model& model) const { return model.source; }
	//Cache of its levels of detail (vegetation::LoadOrBuild)
	std::filesystem::path CacheFile(const Model& model) const { return model.cache; }
	//The models as placement and export know them: ready ones with their variants, the others with none
	std::vector<vegexport::Model> ExportModels() const;
	//Installs models whose loading finished and advances progressive impostor baking; call every frame on the GL thread
	void Update();
	bool ReloadShader();

	const std::vector<Model>& GetModels() const { return models; }
	int LoadingCount() const;
	uint64_t TablesVersion() const { return tablesVersion; }
	bool IsBakingImpostors() const { return !bakeQueue.empty(); }

	//Binds the shader, uploads the camera, sun and fog of the pass and sets the per-frame uniforms
	//@param model - modelScale of the view
	//@param heightScale - world units of height 1 (the y of the instances is a height of the map)
	void BeginDraw(const FrameUniforms::Block& frame, const glm::mat4& model, float heightScale);
	//Buffer of GpuInstance the draws read their instances from
	void SetInstanceBuffer(GLuint buffer) { instanceBuffer = buffer; }
	//Draws instances [firstInstance, firstInstance + instanceCount) of a level of detail of a variant of a ready model
	void Draw(int model, int variant, int lod, int firstInstance, int instanceCount);
	//Draws all meshes of a model with the model's commands (Model::commands) as DrawElementsIndirectCommand, starting at
	//firstCommand of the buffer bound to GL_DRAW_INDIRECT_BUFFER
	void DrawMeshesIndirect(int model, int firstCommand);

	//Impostors: each variant of a tree rendered from impostorFrames x impostorFrames directions of the upper hemisphere into
	//cells of impostorCell pixels (octahedral mapping, Impostor.h); far away a camera-facing quad blends the four nearest frames
	static constexpr int impostorFrames = 8;
	static constexpr int impostorCell = 128;
	static constexpr int impostorViewsPerFrame = 8;
	//Variants of a model with impostors at most (MAX_VARIANTS in impostor_vertex.shader)
	static constexpr int maxImpostorVariants = 16;
	bool HasImpostors(int model) const { return models[model].impostorAlbedo != 0; }
	//As BeginDraw, for DrawImpostorsIndirect
	//@param eye - camera position before modelScale (the impostors face it)
	void BeginImpostorDraw(const FrameUniforms::Block& frame, const glm::mat4& model, const glm::vec3& eye, float heightScale);
	//Draws the impostors of a model: one DrawArraysIndirectCommand per variant, starting at firstCommand of the impostor commands,
	//which begin commandsAt bytes into the buffer bound to GL_DRAW_INDIRECT_BUFFER (the variant of an instance is in its data);
	//nothing without impostors
	void DrawImpostorsIndirect(int model, int firstCommand, GLintptr commandsAt);
	//Albedo atlas of a variant (premultiplied RGBA, rows from the bottom up), ImpostorSize() pixels square; empty without impostors
	std::vector<unsigned char> ImpostorAtlas(int model, int variant) const;
	static int ImpostorSize() { return impostorFrames * impostorCell; }

	//Name of a loading state shown to the user
	static const char* StateName(State state);

	//Picture of a ready model from the preview camera, PreviewSize() pixels square, RGBA rows from the bottom up
	//@param yaw, pitch - direction of the camera around the model in radians
	std::vector<unsigned char> PreviewImage(int model, int variant, int lod, float yaw, float pitch, bool wireframe, const LightSource& light);
	static int PreviewSize();

private:
	//The "Vegetation" tab (RenderPanels::VegetationModelList) drives the preview and its settings
	friend struct RenderPanels;

	struct Loaded;
	//What a worker needs to load one model, copied from the list (workers never read models)
	struct LoadJob {
		size_t index = 0;
		uint64_t listVersion = 0;
		std::filesystem::path source, cache;
		std::vector<uint32_t> lodTargets;
		float scale = 1.0f;
		std::string missingHint;	//error shown when the source is missing
	};
	//Preview of the tab: what is selected and how it is turned, and the framebuffer it is rendered into
	struct Preview {
		GLuint framebuffer = 0, color = 0, depth = 0, instances = 0;
		int selected = 0;
		int variant = 0;
		int lod = 0;
		float yaw = 0.6f;
		float pitch = 0.25f;
		bool autoRotate = true;
		bool wireframe = false;
		double lastTime = 0.0;
		int renderedModel = -1;
		int renderedVariant = -1;
		int renderedLod = -1;
		float renderedYaw = 0.0f;
		float renderedPitch = 0.0f;
		float renderedNormalStrength = -1.0f;
		float renderedSpecularStrength = -1.0f;
		glm::vec3 renderedLightDir = glm::vec3(0.0f);
		bool renderedWireframe = false;
		bool renderedReady = false;
		bool valid = false;

		Preview() = default;
		Preview(const Preview&) = delete;
		Preview& operator=(const Preview&) = delete;
		~Preview();
	};
	struct BakeJob {
		size_t modelIndex = 0;
		GLuint albedo = 0, normal = 0;
		int nextVariant = 0;
		int nextView = 0;
	};

	//Runs on a worker: cache or glTF, then textures; no OpenGL here
	static Loaded Load(const LoadJob& job);
	void Install(size_t index, Loaded& loaded);
	//Fills the list from a set (stand-ins, paths), grows listVersion and queues the loading of every model
	void BuildList(const modelsets::Set& set);
	//Reads a set and replaces the list by it, the active one too (SwitchSet, ReloadSet)
	bool ReplaceList(const std::string& setId, std::string& error);
	//Deletes the GL objects of every model and the impostors being baked
	void ReleaseModels();
	//Queues progressive impostor baking for an installed tree (completed across frames by StepImpostorBaking)
	void EnqueueImpostorBake(size_t index);
	void StepImpostorBaking(int maxViews = impostorViewsPerFrame);
	//Preview of the tab: turns the camera and renders the selected model
	//@param now - time in seconds (the automatic rotation follows it)
	void DrawPreview(const LightSource& light, double now);
	//Renders a model into the preview framebuffer
	void RenderPreview(int model, int variant, int lod, float yaw, float pitch, bool wireframe, const LightSource& light);

	std::string resourceDir;
	std::vector<Model> models;
	std::unique_ptr<Shader> shader;
	FrameUniforms frameUniforms;
	std::unique_ptr<Shader> impostorShader;
	GLuint fallbackAlbedo = 0, fallbackDetail = 0;
	//Impostor quads: only the instance attributes (binding 0, divisor 1)
	GLuint impostorVao = 0;
	GLuint instanceBuffer = 0;
	//Framebuffer and depth of impostor baking, made with the first tree
	GLuint bakeFramebuffer = 0, bakeDepth = 0;
	std::vector<BakeJob> bakeQueue;
	uint64_t tablesVersion = 1;
	std::string activeSet;
	uint64_t listVersion = 0;

	//Background loading: workers take jobs from the queue and leave the results (with the list version of the job) in finished
	struct Finished {
		size_t index = 0;
		uint64_t listVersion = 0;
		std::unique_ptr<Loaded> loaded;
	};
	std::vector<std::thread> workers;
	std::mutex jobsMutex;
	std::condition_variable jobsReady;
	std::deque<LoadJob> jobs;
	std::atomic<bool> stopping = false;
	std::mutex finishedMutex;
	std::vector<Finished> finished;

	std::unique_ptr<Preview> preview;
	float normalStrength = 1.0f;
	float specularStrength = 0.3f;
};
