#include "VegetationModels.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>

#include <nlohmann/json.hpp>
#include "stb_image.h"
#include "glm/gtc/matrix_transform.hpp"

#include "GpuBindings.h"
#include "Impostor.h"
#include "LightSource.h"

namespace {
	//Values of a map the material does not have
	constexpr unsigned char flatNormal = 128;
	constexpr unsigned char defaultRoughness = 220;
	constexpr unsigned char noOcclusion = 255;
	//Models loaded at the same time; a large tree takes a few hundred MB while its levels are built
	constexpr unsigned int maxWorkers = 4;
	//Texture units of the maps (layout(binding) in the shaders)
	constexpr int albedoUnit = binding::unit::plantAlbedo;
	constexpr int detailUnit = binding::unit::plantDetail;
	constexpr int impostorAlbedoUnit = binding::unit::impostorAlbedo;
	constexpr int impostorNormalUnit = binding::unit::impostorNormal;
	constexpr int previewSize = 512;

	//Instance attributes (VegetationModels::GpuInstance) at two consecutive locations from a binding with divisor 1
	void SetInstanceAttributes(GLuint vao, GLuint firstLocation, GLuint binding)
	{
		for (GLuint a = 0; a < 2; a++) {
			glEnableVertexArrayAttrib(vao, firstLocation + a);
			glVertexArrayAttribFormat(vao, firstLocation + a, 4, GL_FLOAT, GL_FALSE, a * sizeof(glm::vec4));
			glVertexArrayAttribBinding(vao, firstLocation + a, binding);
		}
		glVertexArrayBindingDivisor(vao, binding, 1);
	}

	//Centre and radius (metres of the model) of the sphere around a variant: what an impostor frame shows
	void BoundingSphere(const vegetation::Variant& variant, glm::vec3& center, float& radius)
	{
		center = (variant.boundsMin + variant.boundsMax) / 2.0f;
		radius = std::max(glm::length(variant.boundsMax - variant.boundsMin) / 2.0f, 0.01f);
	}

	struct Image {
		int width = 0, height = 0;
		std::vector<unsigned char> pixels;
	};

	//Loads an image with the given number of channels, rows as stored: glTF texture coordinates start at the top-left corner
	bool LoadImage(const std::filesystem::path& path, int channels, Image& image)
	{
		if (!std::filesystem::exists(path)) {
			return false;
		}
		stbi_set_flip_vertically_on_load_thread(0);
		unsigned char* data = stbi_load(path.string().c_str(), &image.width, &image.height, nullptr, channels);
		if (!data) {
			std::cout << "[ERROR] VegetationModels: cannot decode " << path.string() << ": " << stbi_failure_reason() << std::endl;
			return false;
		}
		image.pixels.assign(data, data + static_cast<size_t>(image.width) * image.height * channels);
		stbi_image_free(data);
		return true;
	}

	//Bilinear copy of an image at another size
	Image Resample(const Image& source, int channels, int width, int height)
	{
		if (source.width == width && source.height == height) {
			return source;
		}
		Image result;
		result.width = width;
		result.height = height;
		result.pixels.resize(static_cast<size_t>(width) * height * channels);
		for (int y = 0; y < height; y++) {
			const float sy = std::clamp((static_cast<float>(y) + 0.5f) * source.height / height - 0.5f, 0.0f, static_cast<float>(source.height - 1));
			const int y0 = static_cast<int>(sy), y1 = std::min(y0 + 1, source.height - 1);
			const float fy = sy - static_cast<float>(y0);
			for (int x = 0; x < width; x++) {
				const float sx = std::clamp((static_cast<float>(x) + 0.5f) * source.width / width - 0.5f, 0.0f, static_cast<float>(source.width - 1));
				const int x0 = static_cast<int>(sx), x1 = std::min(x0 + 1, source.width - 1);
				const float fx = sx - static_cast<float>(x0);
				for (int c = 0; c < channels; c++) {
					auto at = [&](int px, int py) { return static_cast<float>(source.pixels[(static_cast<size_t>(py) * source.width + px) * channels + c]); };
					const float value = (at(x0, y0) * (1 - fx) + at(x1, y0) * fx) * (1 - fy) + (at(x0, y1) * (1 - fx) + at(x1, y1) * fx) * fy;
					result.pixels[(static_cast<size_t>(y) * width + x) * channels + c] = static_cast<unsigned char>(value + 0.5f);
				}
			}
		}
		return result;
	}

	GLuint CreateTexture(int width, int height, const unsigned char* rgba, bool mipmaps)
	{
		GLuint id = 0;
		glCreateTextures(GL_TEXTURE_2D, 1, &id);
		const int levels = mipmaps ? 1 + static_cast<int>(std::floor(std::log2(static_cast<float>(std::max(width, height))))) : 1;
		glTextureStorage2D(id, levels, GL_RGBA8, width, height);
		glTextureSubImage2D(id, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
		glTextureParameteri(id, GL_TEXTURE_MIN_FILTER, mipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
		glTextureParameteri(id, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTextureParameteri(id, GL_TEXTURE_WRAP_S, GL_REPEAT);
		glTextureParameteri(id, GL_TEXTURE_WRAP_T, GL_REPEAT);
		if (mipmaps) {
			glGenerateTextureMipmap(id);
			if (GLEW_ARB_texture_filter_anisotropic || GLEW_EXT_texture_filter_anisotropic) {
				GLfloat maxAnisotropy = 1.0f;
				glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maxAnisotropy);
				glTextureParameterf(id, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::min(8.0f, maxAnisotropy));
			}
		}
		return id;
	}
}

const char* VegetationModels::StateName(State state)
{
	switch (state) {
	case State::MISSING: return "not downloaded";
	case State::LOADING: return "loading...";
	case State::READY: return "ready";
	case State::FAILED: return "failed";
	}
	return "";
}

//Result of loading one model on a worker
struct VegetationModels::Loaded {
	State state = State::FAILED;
	std::string error;
	vegetation::ModelMesh mesh;
	bool fromCache = false;
	double ms = 0.0;
	//Packed maps per material (RGBA, width x height); empty = no texture, the fallback is used
	struct Maps {
		int width = 0, height = 0;
		std::vector<unsigned char> albedo, detail;
	};
	std::vector<Maps> maps;
};

VegetationModels::Preview::~Preview()
{
	glDeleteFramebuffers(1, &framebuffer);
	glDeleteTextures(1, &color);
	glDeleteRenderbuffers(1, &depth);
	glDeleteBuffers(1, &instances);
}

VegetationModels::VegetationModels() = default;

VegetationModels::~VegetationModels()
{
	{
		std::lock_guard lock(jobsMutex);
		stopping = true;
		jobs.clear();
	}
	jobsReady.notify_all();
	for (std::thread& worker : workers) {
		worker.join();
	}
	ReleaseModels();
	glDeleteTextures(1, &fallbackAlbedo);
	glDeleteTextures(1, &fallbackDetail);
	glDeleteVertexArrays(1, &impostorVao);
	glDeleteFramebuffers(1, &bakeFramebuffer);
	glDeleteRenderbuffers(1, &bakeDepth);
}

void VegetationModels::ReleaseModels()
{
	for (const BakeJob& job : bakeQueue) {
		glDeleteTextures(1, &job.albedo);
		glDeleteTextures(1, &job.normal);
	}
	bakeQueue.clear();
	for (Model& model : models) {
		glDeleteVertexArrays(1, &model.vao);
		glDeleteBuffers(1, &model.vertexBuffer);
		glDeleteBuffers(1, &model.indexBuffer);
		glDeleteTextures(static_cast<GLsizei>(model.albedo.size()), model.albedo.data());
		glDeleteTextures(static_cast<GLsizei>(model.detail.size()), model.detail.data());
		glDeleteTextures(1, &model.impostorAlbedo);
		glDeleteTextures(1, &model.impostorNormal);
	}
	models.clear();
}

void VegetationModels::BuildList(const modelsets::Set& set)
{
	const std::vector<std::vector<std::string>> aliases = modelsets::StandInAliases(set, modelsets::KnownKinds(resourceDir));
	for (const auto& [kind, name] : set.fallback) {
		if (std::none_of(set.models.begin(), set.models.end(), [&](const modelsets::Entry& e) { return e.name == name; })) {
			std::cout << "[LOG] VegetationModels: set " << set.id << ": the stand-in for " << kind << " \"" << name
				<< "\" is not in the set, missing " << kind << " models get none" << std::endl;
		}
	}
	models.clear();
	models.reserve(set.models.size());
	for (size_t i = 0; i < set.models.size(); i++) {
		const modelsets::Entry& entry = set.models[i];
		Model model;
		model.name = entry.name;
		model.asset = entry.asset;
		model.kind = entry.kind;
		model.lodTargets = entry.lods;
		model.scale = entry.scale;
		model.aliases = aliases[i];
		model.exportAsset = modelsets::ExportAsset(set, entry);
		model.source = modelsets::SourceFile(set, entry);
		model.cache = modelsets::CacheFile(resourceDir, set, entry);
		models.push_back(std::move(model));
	}
	activeSet = set.id;
	listVersion++;
	tablesVersion++;
	{
		std::lock_guard lock(jobsMutex);
		jobs.clear();
		for (size_t i = 0; i < models.size(); i++) {
			const Model& model = models[i];
			jobs.push_back({ i, listVersion, model.source, model.cache, model.lodTargets, model.scale,
				set.id == modelsets::defaultId ? "run python tools/fetch_models.py" : "missing " + model.source.string() });
		}
	}
	jobsReady.notify_all();
	std::cout << "[LOG] VegetationModels: model set " << set.id << ", loading " << models.size() << " models" << std::endl;
}

bool VegetationModels::SwitchSet(const std::string& setId, std::string& error)
{
	if (setId == activeSet) {
		return true;
	}
	return ReplaceList(setId, error);
}

bool VegetationModels::ReloadSet(std::string& error)
{
	return ReplaceList(activeSet, error);
}

void VegetationModels::SelectPreview(const std::string& name)
{
	if (!preview) {
		return;
	}
	for (size_t i = 0; i < models.size(); i++) {
		if (models[i].name == name) {
			preview->selected = static_cast<int>(i);
			preview->variant = 0;
			preview->lod = 0;
			preview->valid = false;
			break;
		}
	}
}

bool VegetationModels::ReplaceList(const std::string& setId, std::string& error)
{
	modelsets::Set set;
	if (!modelsets::ReadSet(resourceDir, setId, set, error)) {
		std::cout << "[ERROR] VegetationModels: " << error << std::endl;
		return false;
	}
	ReleaseModels();
	{
		std::lock_guard lock(finishedMutex);
		finished.clear();
	}
	if (preview) {
		preview->selected = 0;
		preview->variant = 0;
		preview->lod = 0;
		preview->valid = false;
		preview->renderedModel = -1;
	}
	BuildList(set);
	return true;
}

std::vector<std::string> VegetationModels::SetIds() const
{
	return modelsets::ListSets(resourceDir);
}

std::vector<vegexport::Model> VegetationModels::ExportModels() const
{
	std::vector<vegexport::Model> list;
	for (const Model& m : models) {
		const bool ready = m.state == State::READY && !m.variants.empty();
		vegexport::Model e{ m.name, m.kind, m.exportAsset, ready ? static_cast<int>(m.variants.size()) : 0, m.source, m.lodTargets, m.cache,
			vegetation::SinksOf(m.variants) };
		e.scale = m.scale;
		e.aliases = m.aliases;
		list.push_back(std::move(e));
	}
	return list;
}

bool VegetationModels::Initialize(const std::string& _resourceDir, const std::string& setId)
{
	resourceDir = _resourceDir;
	shader = std::make_unique<Shader>("res/shaders/VegetationShaders/vegetation_vertex.shader", "res/shaders/VegetationShaders/vegetation_fragment.shader");
	impostorShader = std::make_unique<Shader>("res/shaders/VegetationShaders/impostor_vertex.shader", "res/shaders/VegetationShaders/impostor_fragment.shader");
	if (!shader->IsValid() || !impostorShader->IsValid()) {
		std::cout << "[ERROR] VegetationModels: the shaders could not be built" << std::endl;
		return false;
	}
	glCreateVertexArrays(1, &impostorVao);
	SetInstanceAttributes(impostorVao, 0, 0);
	modelsets::Set set;
	std::string error;
	if (!modelsets::ReadSet(resourceDir, setId, set, error)) {
		std::cout << "[ERROR] VegetationModels: " << error << std::endl;
		if (setId == modelsets::defaultId || !modelsets::ReadSet(resourceDir, modelsets::defaultId, set, error)) {
			std::cout << "[ERROR] VegetationModels: " << error << std::endl;
			return false;
		}
		std::cout << "[LOG] VegetationModels: model set " << setId << " not read, the default set is used" << std::endl;
	}

	//White: glTF multiplies the base color factor (Material::baseColor) into a white map where a material has none
	const unsigned char neutralAlbedo[4] = { 255, 255, 255, 255 };
	const unsigned char neutralDetail[4] = { flatNormal, flatNormal, defaultRoughness, noOcclusion };
	fallbackAlbedo = CreateTexture(1, 1, neutralAlbedo, false);
	fallbackDetail = CreateTexture(1, 1, neutralDetail, false);

	glm::vec4 single[2] = { glm::vec4(0.0f, 0.0f, 0.0f, 1.0f), glm::vec4(0.0f) };
	preview = std::make_unique<Preview>();
	glCreateBuffers(1, &preview->instances);
	glNamedBufferStorage(preview->instances, sizeof(single), single, 0);
	glCreateTextures(GL_TEXTURE_2D, 1, &preview->color);
	glTextureStorage2D(preview->color, 1, GL_RGBA8, previewSize, previewSize);
	glTextureParameteri(preview->color, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTextureParameteri(preview->color, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glCreateRenderbuffers(1, &preview->depth);
	glNamedRenderbufferStorage(preview->depth, GL_DEPTH_COMPONENT24, previewSize, previewSize);
	glCreateFramebuffers(1, &preview->framebuffer);
	glNamedFramebufferTexture(preview->framebuffer, GL_COLOR_ATTACHMENT0, preview->color, 0);
	glNamedFramebufferRenderbuffer(preview->framebuffer, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, preview->depth);

	const unsigned int workerCount = std::clamp(std::thread::hardware_concurrency() / 2, 1u, maxWorkers);
	for (unsigned int i = 0; i < workerCount; i++) {
		workers.emplace_back([this] {
			while (true) {
				LoadJob job;
				{
					std::unique_lock lock(jobsMutex);
					jobsReady.wait(lock, [this] { return stopping || !jobs.empty(); });
					if (stopping) {
						return;
					}
					job = std::move(jobs.front());
					jobs.pop_front();
				}
				auto loaded = std::make_unique<Loaded>(Load(job));
				std::lock_guard lock(finishedMutex);
				finished.push_back({ job.index, job.listVersion, std::move(loaded) });
			}
		});
	}
	std::cout << "[LOG] VegetationModels: " << workerCount << " loading threads" << std::endl;
	BuildList(set);
	return true;
}

VegetationModels::Loaded VegetationModels::Load(const LoadJob& job)
{
	const auto start = std::chrono::steady_clock::now();
	Loaded loaded;
	const std::filesystem::path folder = job.source.parent_path();
	if (!std::filesystem::exists(job.source)) {
		loaded.state = State::MISSING;
		loaded.error = job.missingHint;
		return loaded;
	}
	std::string cacheError;
	if (!vegetation::LoadOrBuild(job.source, job.cache, job.lodTargets, job.scale, loaded.mesh, loaded.fromCache, cacheError)) {
		loaded.state = State::FAILED;
		loaded.error = cacheError;
		return loaded;
	}
	if (!cacheError.empty()) {
		std::cout << "[ERROR] VegetationModels: " << cacheError << std::endl;
	}

	for (const vegetation::Material& material : loaded.mesh.materials) {
		Loaded::Maps maps;
		Image albedo;
		if (!material.albedo.empty() && LoadImage(folder / material.albedo, 4, albedo)) {
			maps.width = albedo.width;
			maps.height = albedo.height;
			const size_t texels = static_cast<size_t>(maps.width) * maps.height;
			//The other maps are resized to the albedo if they differ
			auto load = [&](const std::string& name, int channels, Image& image) {
				if (name.empty() || !LoadImage(folder / name, channels, image)) {
					return false;
				}
				image = Resample(image, channels, maps.width, maps.height);
				return true;
			};
			Image alpha, normal, arm;
			const bool hasAlpha = load(material.alpha, 1, alpha);
			const bool hasNormal = load(material.normal, 3, normal);
			const bool hasArm = load(material.arm, 3, arm);
			maps.albedo.resize(texels * 4);
			maps.detail.resize(texels * 4);
			for (size_t i = 0; i < texels; i++) {
				maps.albedo[i * 4 + 0] = albedo.pixels[i * 4 + 0];
				maps.albedo[i * 4 + 1] = albedo.pixels[i * 4 + 1];
				maps.albedo[i * 4 + 2] = albedo.pixels[i * 4 + 2];
				maps.albedo[i * 4 + 3] = hasAlpha ? alpha.pixels[i] : albedo.pixels[i * 4 + 3];
				maps.detail[i * 4 + 0] = hasNormal ? normal.pixels[i * 3 + 0] : flatNormal;
				maps.detail[i * 4 + 1] = hasNormal ? normal.pixels[i * 3 + 1] : flatNormal;
				maps.detail[i * 4 + 2] = hasArm ? arm.pixels[i * 3 + 1] : defaultRoughness;
				maps.detail[i * 4 + 3] = hasArm ? arm.pixels[i * 3 + 0] : noOcclusion;
			}
		}
		loaded.maps.push_back(std::move(maps));
	}
	loaded.state = State::READY;
	loaded.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	return loaded;
}

void VegetationModels::Install(size_t index, Loaded& loaded)
{
	Model& model = models[index];
	model.state = loaded.state;
	model.error = loaded.error;
	if (loaded.state != State::READY) {
		std::cout << "[LOG] VegetationModels: " << model.name << ": " << StateName(loaded.state) << " (" << loaded.error << ")" << std::endl;
		return;
	}
	const vegetation::ModelMesh& mesh = loaded.mesh;
	model.variants = mesh.variants;
	model.materials = mesh.materials;
	model.fromCache = loaded.fromCache;
	model.loadMs = loaded.ms;

	glCreateVertexArrays(1, &model.vao);
	glCreateBuffers(1, &model.vertexBuffer);
	glCreateBuffers(1, &model.indexBuffer);
	glNamedBufferStorage(model.vertexBuffer, static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(vegetation::Vertex)), mesh.vertices.data(), 0);
	glNamedBufferStorage(model.indexBuffer, static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(uint32_t)), mesh.indices.data(), 0);
	glVertexArrayVertexBuffer(model.vao, 0, model.vertexBuffer, 0, sizeof(vegetation::Vertex));
	glVertexArrayElementBuffer(model.vao, model.indexBuffer);
	const GLuint offsets[3] = { offsetof(vegetation::Vertex, position), offsetof(vegetation::Vertex, normal), offsetof(vegetation::Vertex, uv) };
	const GLint sizes[3] = { 3, 3, 2 };
	for (GLuint a = 0; a < 3; a++) {
		glEnableVertexArrayAttrib(model.vao, a);
		glVertexArrayAttribFormat(model.vao, a, sizes[a], GL_FLOAT, GL_FALSE, offsets[a]);
		glVertexArrayAttribBinding(model.vao, a, 0);
	}
	SetInstanceAttributes(model.vao, 3, 1);
	//Indirect commands of all parts of all levels, grouped by material so one multi-draw per material draws them
	for (int v = 0; v < static_cast<int>(model.variants.size()); v++) {
		for (int l = 0; l < static_cast<int>(model.variants[v].lods.size()); l++) {
			for (const vegetation::Part& part : model.variants[v].lods[l].parts) {
				model.commands.push_back({ part.indexCount, part.firstIndex, v, l });
				model.commandMaterial.push_back(part.material);
			}
		}
	}
	std::vector<size_t> order(model.commands.size());
	for (size_t i = 0; i < order.size(); i++) {
		order[i] = i;
	}
	std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return model.commandMaterial[a] < model.commandMaterial[b]; });
	std::vector<MeshCommand> sorted;
	std::vector<int> sortedMaterial;
	for (size_t i : order) {
		sorted.push_back(model.commands[i]);
		sortedMaterial.push_back(model.commandMaterial[i]);
	}
	model.commands.swap(sorted);
	model.commandMaterial.swap(sortedMaterial);
	for (int c = 0; c < static_cast<int>(model.commands.size()); c++) {
		if (model.runs.empty() || model.runs.back().material != model.commandMaterial[c]) {
			model.runs.push_back({ model.commandMaterial[c], c, 0 });
		}
		model.runs.back().count++;
	}
	for (const Loaded::Maps& maps : loaded.maps) {
		if (maps.albedo.empty()) {
			model.albedo.push_back(0);
			model.detail.push_back(0);
			continue;
		}
		model.albedo.push_back(CreateTexture(maps.width, maps.height, maps.albedo.data(), true));
		model.detail.push_back(CreateTexture(maps.width, maps.height, maps.detail.data(), true));
	}
	tablesVersion++;
	EnqueueImpostorBake(index);
	std::cout << "[LOG] VegetationModels: " << model.name << " ready in " << static_cast<int>(model.loadMs) << " ms"
		<< (model.fromCache ? " (cache)" : " (levels built)") << std::endl;
}

void VegetationModels::EnqueueImpostorBake(size_t index)
{
	const Model& model = models[index];
	if (model.kind != "tree" || model.variants.empty() || static_cast<int>(model.variants.size()) > maxImpostorVariants) {
		return;
	}
	const int size = ImpostorSize();
	const int layers = static_cast<int>(model.variants.size());
	const int levels = 1 + static_cast<int>(std::floor(std::log2(static_cast<float>(size))));
	BakeJob job;
	job.modelIndex = index;
	for (GLuint* texture : { &job.albedo, &job.normal }) {
		glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, texture);
		glTextureStorage3D(*texture, levels, GL_RGBA8, size, size, layers);
		glTextureParameteri(*texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTextureParameteri(*texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTextureParameteri(*texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTextureParameteri(*texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}
	if (!bakeFramebuffer) {
		glCreateRenderbuffers(1, &bakeDepth);
		glNamedRenderbufferStorage(bakeDepth, GL_DEPTH_COMPONENT24, size, size);
		glCreateFramebuffers(1, &bakeFramebuffer);
		glNamedFramebufferRenderbuffer(bakeFramebuffer, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, bakeDepth);
		const GLenum buffers[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
		glNamedFramebufferDrawBuffers(bakeFramebuffer, 2, buffers);
	}
	bakeQueue.push_back(job);
}

void VegetationModels::StepImpostorBaking(int maxViews)
{
	if (bakeQueue.empty() || maxViews <= 0) {
		return;
	}
	const int size = ImpostorSize();
	const int totalViews = impostorFrames * impostorFrames;
	GLint viewport[4], framebuffer = 0;
	GLfloat clearColor[4];
	glGetIntegerv(GL_VIEWPORT, viewport);
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
	glGetFloatv(GL_COLOR_CLEAR_VALUE, clearColor);
	const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST), culling = glIsEnabled(GL_CULL_FACE), depthTest = glIsEnabled(GL_DEPTH_TEST);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_CULL_FACE);
	glEnable(GL_DEPTH_TEST);
	glBindFramebuffer(GL_FRAMEBUFFER, bakeFramebuffer);
	SetInstanceBuffer(preview->instances);
	glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
	//Unused while baking (the albedo is unlit), but BeginDraw sets its uniforms
	LightSource light;

	int viewsRemaining = maxViews;
	size_t boundModel = SIZE_MAX;
	int boundVariant = -1;
	while (!bakeQueue.empty() && viewsRemaining > 0) {
		BakeJob& job = bakeQueue.front();
		Model& model = models[job.modelIndex];
		const int layers = static_cast<int>(model.variants.size());
		bool incomplete = false;
		while (job.nextVariant < layers && viewsRemaining > 0) {
			const int v = job.nextVariant;
			if (boundModel != job.modelIndex || boundVariant != v) {
				glNamedFramebufferTextureLayer(bakeFramebuffer, GL_COLOR_ATTACHMENT0, job.albedo, 0, v);
				glNamedFramebufferTextureLayer(bakeFramebuffer, GL_COLOR_ATTACHMENT1, job.normal, 0, v);
				boundModel = job.modelIndex;
				boundVariant = v;
				if (job.nextView == 0 && v == 0 && glCheckNamedFramebufferStatus(bakeFramebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
					std::cout << "[ERROR] VegetationModels: the impostor framebuffer is incomplete" << std::endl;
					incomplete = true;
					break;
				}
			}
			if (job.nextView == 0) {
				glViewport(0, 0, size, size);
				//Transparent black outside the model: the mip levels then hold colors premultiplied by the coverage
				glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
			}
			glm::vec3 center;
			float radius;
			BoundingSphere(model.variants[v], center, radius);
			const glm::mat4 projection = glm::ortho(-radius, radius, -radius, radius, radius * 0.5f, radius * 3.5f);
			//Use LOD1 (fallback LOD0) for 128x128 impostor cells
			const int bakeLod = model.variants[v].lods.size() > 1 ? 1 : 0;
			while (job.nextView < totalViews && viewsRemaining > 0) {
				const int i = job.nextView % impostorFrames;
				const int j = job.nextView / impostorFrames;
				const glm::vec3 direction = impostor::FrameDirection(i, j, impostorFrames);
				glm::vec3 right, up;
				impostor::FrameAxes(direction, right, up);
				const glm::vec3 eye = center + direction * radius * 2.0f;
				glViewport(i * impostorCell, j * impostorCell, impostorCell, impostorCell);
				BeginDraw(FrameUniforms::Make(glm::lookAt(eye, center, up), projection, eye, light, false, 0.0f, 1.0f), glm::mat4(1.0f), 1.0f);
				shader->SetUniform1i("bake", 1);
				Draw(static_cast<int>(job.modelIndex), v, bakeLod, 0, 1);
				job.nextView++;
				viewsRemaining--;
			}
			if (job.nextView >= totalViews) {
				job.nextView = 0;
				job.nextVariant++;
			}
		}
		if (incomplete) {
			glDeleteTextures(1, &job.albedo);
			glDeleteTextures(1, &job.normal);
			bakeQueue.erase(bakeQueue.begin());
			continue;
		}
		if (job.nextVariant >= layers) {
			glGenerateTextureMipmap(job.albedo);
			glGenerateTextureMipmap(job.normal);
			model.impostorAlbedo = job.albedo;
			model.impostorNormal = job.normal;
			tablesVersion++;
			bakeQueue.erase(bakeQueue.begin());
		}
	}

	shader->SetUniform1i("bake", 0);
	glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(framebuffer));
	glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
	glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
	if (scissor) {
		glEnable(GL_SCISSOR_TEST);
	}
	if (culling) {
		glEnable(GL_CULL_FACE);
	}
	if (!depthTest) {
		glDisable(GL_DEPTH_TEST);
	}
}

void VegetationModels::BeginImpostorDraw(const FrameUniforms::Block& frameBlock, const glm::mat4& model, const glm::vec3& eye, float heightScale)
{
	impostorShader->Bind();
	frameUniforms.Upload(frameBlock);
	impostorShader->SetUniform1f("heightScale", heightScale);
	impostorShader->SetModel(model);
	impostorShader->SetUniform3fv("eye", eye);
	impostorShader->SetUniform1i("frames", impostorFrames);
}

void VegetationModels::DrawImpostorsIndirect(int modelIndex, int firstCommand, GLintptr commandsAt)
{
	const Model& model = models[modelIndex];
	if (model.state != State::READY || !model.impostorAlbedo) {
		return;
	}
	glm::vec4 spheres[maxImpostorVariants] = {};
	for (size_t v = 0; v < model.variants.size(); v++) {
		glm::vec3 center;
		float radius;
		BoundingSphere(model.variants[v], center, radius);
		spheres[v] = glm::vec4(center, radius);
	}
	impostorShader->Bind();
	impostorShader->SetUniform4fvArray("variantSpheres", maxImpostorVariants, spheres);
	glBindTextureUnit(impostorAlbedoUnit, model.impostorAlbedo);
	glBindTextureUnit(impostorNormalUnit, model.impostorNormal);
	glVertexArrayVertexBuffer(impostorVao, 0, instanceBuffer, 0, sizeof(GpuInstance));
	glBindVertexArray(impostorVao);
	glMultiDrawArraysIndirect(GL_TRIANGLE_STRIP,
		reinterpret_cast<const void*>(static_cast<uintptr_t>(commandsAt) + static_cast<uintptr_t>(firstCommand) * 4 * sizeof(GLuint)),
		static_cast<GLsizei>(model.variants.size()), 0);
	glBindVertexArray(0);
}

void VegetationModels::DrawMeshesIndirect(int modelIndex, int firstCommand)
{
	const Model& model = models[modelIndex];
	if (model.state != State::READY) {
		return;
	}
	glVertexArrayVertexBuffer(model.vao, 1, instanceBuffer, 0, sizeof(GpuInstance));
	glBindVertexArray(model.vao);
	for (const Model::MaterialRun& run : model.runs) {
		const vegetation::Material& material = model.materials[run.material];
		const GLuint albedo = model.albedo[run.material];
		glBindTextureUnit(albedoUnit, albedo ? albedo : fallbackAlbedo);
		glBindTextureUnit(detailUnit, albedo ? model.detail[run.material] : fallbackDetail);
		shader->SetUniform1i("alphaTest", material.alphaTest);
		shader->SetUniform1i("foliage", material.foliage);
		shader->SetUniform4f("baseColor", material.baseColor.r, material.baseColor.g, material.baseColor.b, material.baseColor.a);
		glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT,
			reinterpret_cast<const void*>(static_cast<uintptr_t>(firstCommand + run.first) * 5 * sizeof(GLuint)), run.count, 0);
	}
	glBindVertexArray(0);
}

std::vector<unsigned char> VegetationModels::ImpostorAtlas(int modelIndex, int variant) const
{
	const Model& model = models[modelIndex];
	if (!model.impostorAlbedo || variant < 0 || variant >= static_cast<int>(model.variants.size())) {
		return {};
	}
	const int size = ImpostorSize();
	std::vector<unsigned char> pixels(static_cast<size_t>(size) * size * 4);
	glGetTextureSubImage(model.impostorAlbedo, 0, 0, 0, variant, size, size, 1, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(pixels.size()), pixels.data());
	return pixels;
}

void VegetationModels::Update()
{
	std::vector<Finished> ready;
	{
		std::lock_guard lock(finishedMutex);
		ready.swap(finished);
	}
	for (Finished& done : ready) {
		//Loaded for a list replaced since (SwitchSet): dropped
		if (done.listVersion == listVersion && done.index < models.size()) {
			Install(done.index, *done.loaded);
		}
	}
	StepImpostorBaking();
}

bool VegetationModels::ReloadShader()
{
	const bool mesh = shader && shader->Reload();
	const bool impostors = impostorShader && impostorShader->Reload();
	if (preview) {
		preview->valid = false;
	}
	return mesh && impostors;
}

int VegetationModels::LoadingCount() const
{
	return static_cast<int>(std::count_if(models.begin(), models.end(), [](const Model& m) { return m.state == State::LOADING; }));
}

void VegetationModels::BeginDraw(const FrameUniforms::Block& frameBlock, const glm::mat4& model, float heightScale)
{
	shader->Bind();
	frameUniforms.Upload(frameBlock);
	shader->SetUniform1f("heightScale", heightScale);
	shader->SetModel(model);
	shader->SetUniform1f("normalStrength", normalStrength);
	shader->SetUniform1f("specularStrength", specularStrength);
	shader->SetUniform1i("bake", 0);
}

void VegetationModels::Draw(int modelIndex, int variant, int lod, int firstInstance, int instanceCount)
{
	const Model& model = models[modelIndex];
	if (model.state != State::READY || variant < 0 || variant >= static_cast<int>(model.variants.size())) {
		return;
	}
	const std::vector<vegetation::Lod>& lods = model.variants[variant].lods;
	if (lod < 0 || lod >= static_cast<int>(lods.size())) {
		return;
	}
	glVertexArrayVertexBuffer(model.vao, 1, instanceBuffer, 0, sizeof(GpuInstance));
	glBindVertexArray(model.vao);
	for (const vegetation::Part& part : lods[lod].parts) {
		const vegetation::Material& material = model.materials[part.material];
		const GLuint albedo = model.albedo[part.material];
		glBindTextureUnit(albedoUnit, albedo ? albedo : fallbackAlbedo);
		glBindTextureUnit(detailUnit, albedo ? model.detail[part.material] : fallbackDetail);
		shader->SetUniform1i("alphaTest", material.alphaTest);
		shader->SetUniform1i("foliage", material.foliage);
		shader->SetUniform4f("baseColor", material.baseColor.r, material.baseColor.g, material.baseColor.b, material.baseColor.a);
		glDrawElementsInstancedBaseInstance(GL_TRIANGLES, static_cast<GLsizei>(part.indexCount), GL_UNSIGNED_INT,
			reinterpret_cast<const void*>(static_cast<uintptr_t>(part.firstIndex) * sizeof(uint32_t)), instanceCount, static_cast<GLuint>(firstInstance));
	}
	glBindVertexArray(0);
}

void VegetationModels::DrawPreview(const LightSource& light, double now)
{
	Preview& p = *preview;
	if (p.autoRotate) {
		p.yaw += static_cast<float>(now - p.lastTime) * 0.5f;
	}
	p.lastTime = now;
	const Model& model = models[p.selected];
	const bool ready = model.state == State::READY && p.variant >= 0 && p.variant < static_cast<int>(model.variants.size());
	const glm::vec3 lightDir = light.GetDirection();
	if (!p.autoRotate && p.valid && p.renderedModel == p.selected && p.renderedVariant == p.variant && p.renderedLod == p.lod
		&& p.renderedYaw == p.yaw && p.renderedPitch == p.pitch && p.renderedWireframe == p.wireframe
		&& p.renderedNormalStrength == normalStrength && p.renderedSpecularStrength == specularStrength
		&& p.renderedLightDir == lightDir && p.renderedReady == ready) {
		return;
	}
	RenderPreview(p.selected, p.variant, p.lod, p.yaw, p.pitch, p.wireframe, light);
	p.renderedModel = p.selected;
	p.renderedVariant = p.variant;
	p.renderedLod = p.lod;
	p.renderedYaw = p.yaw;
	p.renderedPitch = p.pitch;
	p.renderedWireframe = p.wireframe;
	p.renderedNormalStrength = normalStrength;
	p.renderedSpecularStrength = specularStrength;
	p.renderedLightDir = lightDir;
	p.renderedReady = ready;
	p.valid = true;
}

std::vector<unsigned char> VegetationModels::PreviewImage(int modelIndex, int variant, int lod, float yaw, float pitch, bool wireframe, const LightSource& light)
{
	RenderPreview(modelIndex, variant, lod, yaw, pitch, wireframe, light);
	std::vector<unsigned char> pixels(static_cast<size_t>(previewSize) * previewSize * 4);
	glGetTextureImage(preview->color, 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(pixels.size()), pixels.data());
	return pixels;
}

int VegetationModels::PreviewSize()
{
	return previewSize;
}

void VegetationModels::RenderPreview(int modelIndex, int variantIndex, int lod, float yaw, float pitch, bool wireframe, const LightSource& light)
{
	Preview& p = *preview;
	const Model& model = models[modelIndex];
	const bool ready = model.state == State::READY && variantIndex >= 0 && variantIndex < static_cast<int>(model.variants.size());
	GLint viewport[4];
	glGetIntegerv(GL_VIEWPORT, viewport);
	const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
	glDisable(GL_SCISSOR_TEST);
	glBindFramebuffer(GL_FRAMEBUFFER, p.framebuffer);
	glViewport(0, 0, previewSize, previewSize);
	glClearColor(0.16f, 0.18f, 0.22f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	if (ready) {
		const vegetation::Variant& variant = model.variants[variantIndex];
		glEnable(GL_DEPTH_TEST);
		glDisable(GL_CULL_FACE);
		const glm::vec3 center = (variant.boundsMin + variant.boundsMax) / 2.0f;
		const float radius = std::max(glm::length(variant.boundsMax - variant.boundsMin) / 2.0f, 0.01f);
		const glm::vec3 eye = center + radius * 2.6f * glm::vec3(std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw));
		const glm::mat4 view = glm::lookAt(eye, center, glm::vec3(0.0f, 1.0f, 0.0f));
		const glm::mat4 projection = glm::perspective(glm::radians(35.0f), 1.0f, radius * 0.1f, radius * 10.0f);
		BeginDraw(FrameUniforms::Make(view, projection, eye, light, false, 0.0f, 1.0f), glm::mat4(1.0f), 1.0f);
		SetInstanceBuffer(p.instances);
		if (wireframe) {
			glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
		}
		Draw(modelIndex, variantIndex, std::clamp(lod, 0, static_cast<int>(variant.lods.size()) - 1), 0, 1);
		if (wireframe) {
			glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
		}
	}
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
	if (scissor) {
		glEnable(GL_SCISSOR_TEST);
	}
}
