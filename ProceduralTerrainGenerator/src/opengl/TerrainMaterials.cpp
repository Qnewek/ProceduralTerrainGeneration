#include "TerrainMaterials.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>

#include <nlohmann/json.hpp>
#include "stb_image.h"

#include "Biome.h"

//The splat map holds a weight for every material of the list
static_assert(TerrainMaterials::maxMaterials == biome::maxMaterials);

namespace {
	//Values of a map the material does not have
	constexpr unsigned char flatHeight = 128;
	constexpr unsigned char flatNormal = 128;
	constexpr unsigned char defaultRoughness = 200;
	constexpr unsigned char noOcclusion = 255;

	//One material packed into the layouts of both arrays (size * size * 4 bytes each)
	struct PackedMaterial {
		int size = 0;
		std::vector<unsigned char> albedo, detail;
		std::string error;		//empty if the material loaded
	};

	struct Image {
		int width = 0, height = 0;
		std::vector<unsigned char> pixels;
	};

	//Loads an image with the given number of channels, rows from the bottom up as OpenGL expects them
	//(so V grows up the image, as the OpenGL normal map convention assumes)
	//@return false if the file is missing or cannot be decoded
	bool LoadImage(const std::filesystem::path& path, int channels, Image& image)
	{
		if (!std::filesystem::exists(path)) {
			return false;
		}
		stbi_set_flip_vertically_on_load_thread(1);
		unsigned char* data = stbi_load(path.string().c_str(), &image.width, &image.height, nullptr, channels);
		if (!data) {
			std::cout << "[ERROR] TerrainMaterials: cannot decode " << path.string() << ": " << stbi_failure_reason() << std::endl;
			return false;
		}
		image.pixels.assign(data, data + static_cast<size_t>(image.width) * image.height * channels);
		stbi_image_free(data);
		return true;
	}

	//Loads one map (materialsets::MapFile: jpg, jpeg or png) resampled to size x size
	//@return false if the map is missing or cannot be decoded
	bool LoadMap(const std::filesystem::path& folder, const char* stem, int channels, int size, Image& image)
	{
		const std::filesystem::path file = materialsets::MapFile(folder, stem);
		if (file.empty() || !LoadImage(file, channels, image)) {
			return false;
		}
		if (image.width != size || image.height != size) {
			image.pixels = materialsets::ResampleImage(image.pixels, image.width, image.height, channels, size);
			image.width = image.height = size;
		}
		return true;
	}

	//Loads the maps of one material, resampled to the layer size, and packs them; albedo is required, the other maps fall back to
	//neutral values. Runs on a worker thread: no OpenGL here
	PackedMaterial LoadMaterial(const std::filesystem::path& folder, int size)
	{
		PackedMaterial packed;
		Image albedo;
		if (!LoadMap(folder, "albedo", 3, size, albedo)) {
			packed.error = "no albedo in " + folder.string();
			return packed;
		}
		packed.size = size;
		const size_t texels = static_cast<size_t>(packed.size) * packed.size;

		Image height, normal, roughness, ao;
		const bool hasHeight = LoadMap(folder, "height", 1, size, height);
		const bool hasNormal = LoadMap(folder, "normal", 3, size, normal);
		const bool hasRoughness = LoadMap(folder, "roughness", 1, size, roughness);
		const bool hasAo = LoadMap(folder, "ao", 1, size, ao);

		packed.albedo.resize(texels * 4);
		packed.detail.resize(texels * 4);
		for (size_t i = 0; i < texels; i++) {
			packed.albedo[i * 4 + 0] = albedo.pixels[i * 3 + 0];
			packed.albedo[i * 4 + 1] = albedo.pixels[i * 3 + 1];
			packed.albedo[i * 4 + 2] = albedo.pixels[i * 3 + 2];
			packed.albedo[i * 4 + 3] = hasHeight ? height.pixels[i] : flatHeight;
			packed.detail[i * 4 + 0] = hasNormal ? normal.pixels[i * 3 + 0] : flatNormal;
			packed.detail[i * 4 + 1] = hasNormal ? normal.pixels[i * 3 + 1] : flatNormal;
			packed.detail[i * 4 + 2] = hasRoughness ? roughness.pixels[i] : defaultRoughness;
			packed.detail[i * 4 + 3] = hasAo ? ao.pixels[i] : noOcclusion;
		}
		return packed;
	}

	//Layer of a material without textures: its fallback color, flat and smooth
	PackedMaterial FallbackMaterial(int size, glm::vec3 color)
	{
		PackedMaterial packed;
		packed.size = size;
		const size_t texels = static_cast<size_t>(size) * size;
		packed.albedo.resize(texels * 4);
		packed.detail.resize(texels * 4);
		const glm::vec3 rgb = glm::clamp(color, 0.0f, 1.0f) * 255.0f + 0.5f;
		for (size_t i = 0; i < texels; i++) {
			packed.albedo[i * 4 + 0] = static_cast<unsigned char>(rgb.r);
			packed.albedo[i * 4 + 1] = static_cast<unsigned char>(rgb.g);
			packed.albedo[i * 4 + 2] = static_cast<unsigned char>(rgb.b);
			packed.albedo[i * 4 + 3] = flatHeight;
			packed.detail[i * 4 + 0] = flatNormal;
			packed.detail[i * 4 + 1] = flatNormal;
			packed.detail[i * 4 + 2] = defaultRoughness;
			packed.detail[i * 4 + 3] = noOcclusion;
		}
		return packed;
	}

	//Texture array with a full mip chain, repeated and filtered anisotropically
	GLuint CreateArray(int size, int layers)
	{
		GLuint id = 0;
		glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &id);
		const int levels = 1 + static_cast<int>(std::floor(std::log2(static_cast<float>(size))));
		glTextureStorage3D(id, levels, GL_RGBA8, size, size, layers);
		glTextureParameteri(id, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTextureParameteri(id, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTextureParameteri(id, GL_TEXTURE_WRAP_S, GL_REPEAT);
		glTextureParameteri(id, GL_TEXTURE_WRAP_T, GL_REPEAT);
		if (GLEW_ARB_texture_filter_anisotropic || GLEW_EXT_texture_filter_anisotropic) {
			GLfloat maxAnisotropy = 1.0f;
			glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maxAnisotropy);
			glTextureParameterf(id, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::min(16.0f, maxAnisotropy));
		}
		return id;
	}
}

TerrainMaterials::~TerrainMaterials()
{
	//A decoding set holds no GL objects; the futures of std::async wait for it when destroyed
	jobs.clear();
	glDeleteTextures(1, &albedoArray);
	glDeleteTextures(1, &detailArray);
	glDeleteBuffers(1, &blockBuffer);
}

std::vector<engineexport::MaterialTextures> TerrainMaterials::ExportTextures(float metresPerTexel) const
{
	std::vector<engineexport::MaterialTextures> list;
	for (const TerrainMaterial& m : materials) {
		engineexport::MaterialTextures t;
		t.folder = std::filesystem::path(textureFolder) / m.asset;
		t.tileMetres = engineexport::TileMetres(m.tileSize, textureScale, metresPerTexel);
		for (int c = 0; c < 3; c++) {
			t.fallbackColor[c] = m.fallbackColor[c];
		}
		list.push_back(std::move(t));
	}
	return list;
}

struct TerrainMaterials::Loaded {
	materialsets::Set set;
	std::vector<PackedMaterial> packed;		//one per material, fallback layers included
	int layerSize = 0;
};

std::shared_ptr<TerrainMaterials::Loaded> TerrainMaterials::Load(materialsets::Set set)
{
	auto loaded = std::make_shared<Loaded>();
	//Layer size: the set's resolution, else the albedo size of the first material whose albedo can be read
	int size = set.resolution;
	for (size_t i = 0; size == 0 && i < set.materials.size(); i++) {
		const std::filesystem::path albedo = materialsets::MapFile(set.folder / set.materials[i].asset, "albedo");
		int width = 0, height = 0, channels = 0;
		if (!albedo.empty() && stbi_info(albedo.string().c_str(), &width, &height, &channels) && width > 0 && height > 0) {
			size = std::max(width, height);
		}
	}
	const bool anyTexture = size > 0;
	if (!anyTexture) {
		size = 4;	//no textures at all: tiny layers of fallback colors
	}

	//JPEG decoding takes most of the time, so every material decodes on its own thread
	std::vector<std::future<PackedMaterial>> decoding;
	for (const TerrainMaterial& material : set.materials) {
		decoding.push_back(std::async(std::launch::async, LoadMaterial, set.folder / material.asset, size));
	}
	for (size_t i = 0; i < decoding.size(); i++) {
		PackedMaterial p = decoding[i].get();
		TerrainMaterial& material = set.materials[i];
		material.loaded = p.error.empty();
		if (!material.loaded) {
			if (anyTexture) {
				std::cout << "[LOG] TerrainMaterials: " << material.name << " uses its fallback color (" << p.error << ")" << std::endl;
			}
			p = FallbackMaterial(size, material.fallbackColor);
		}
		loaded->packed.push_back(std::move(p));
	}
	if (!anyTexture) {
		std::cout << "[LOG] TerrainMaterials: set " << set.id << " has no textures"
			<< (set.id == materialsets::defaultId ? ", run tools/fetch_textures.py to download them" : " in " + set.folder.string()) << std::endl;
	}
	loaded->layerSize = size;
	loaded->set = std::move(set);
	return loaded;
}

void TerrainMaterials::Install(Loaded& loaded)
{
	const int layers = static_cast<int>(loaded.set.materials.size());
	const GLuint newAlbedo = CreateArray(loaded.layerSize, layers);
	const GLuint newDetail = CreateArray(loaded.layerSize, layers);
	for (int i = 0; i < layers; i++) {
		const PackedMaterial& p = loaded.packed[i];
		glTextureSubImage3D(newAlbedo, 0, 0, 0, i, loaded.layerSize, loaded.layerSize, 1, GL_RGBA, GL_UNSIGNED_BYTE, p.albedo.data());
		glTextureSubImage3D(newDetail, 0, 0, 0, i, loaded.layerSize, loaded.layerSize, 1, GL_RGBA, GL_UNSIGNED_BYTE, p.detail.data());
	}
	glGenerateTextureMipmap(newAlbedo);
	glGenerateTextureMipmap(newDetail);
	glDeleteTextures(1, &albedoArray);
	glDeleteTextures(1, &detailArray);
	albedoArray = newAlbedo;
	detailArray = newDetail;
	if (!blockBuffer) {
		glCreateBuffers(1, &blockBuffer);
		glNamedBufferStorage(blockBuffer, sizeof(Block), nullptr, GL_DYNAMIC_STORAGE_BIT);
	}

	materials = std::move(loaded.set.materials);
	layerSize = loaded.layerSize;
	textureFolder = loaded.set.folder.string();
	activeSet = loaded.set.id;
	fallback = loaded.set.fallback;
	previewMaterial = fallback;
	blockOutdated = true;
	listVersion++;
	const int loadedCount = static_cast<int>(std::count_if(materials.begin(), materials.end(), [](const TerrainMaterial& m) { return m.loaded; }));
	std::cout << "[LOG] TerrainMaterials: set " << activeSet << ", " << loadedCount << " of " << layers << " materials loaded, " << layerSize << " px"
		<< std::endl;
}

bool TerrainMaterials::Initialize(const std::string& texturesDir, const std::string& setId)
{
	texturesRoot = texturesDir;
	materialsets::Set set;
	std::string error;
	if (!materialsets::ReadSet(texturesDir, setId, set, error)) {
		std::cout << "[ERROR] TerrainMaterials: " << error << std::endl;
		if (setId == materialsets::defaultId || !materialsets::ReadSet(texturesDir, materialsets::defaultId, set, error)) {
			std::cout << "[ERROR] TerrainMaterials: " << error << std::endl;
			return false;
		}
		std::cout << "[LOG] TerrainMaterials: material set " << setId << " not read, the default set is used" << std::endl;
	}
	Install(*Load(std::move(set)));
	return true;
}

bool TerrainMaterials::SwitchSet(const std::string& setId, std::string& error)
{
	if (setId == (pendingSet.empty() ? activeSet : pendingSet)) {
		return true;
	}
	//Back to the active set while another is decoding: that one is dropped when it finishes
	if (setId == activeSet) {
		wanted = ++nextTicket;
		pendingSet.clear();
		return true;
	}
	return StartLoad(setId, error);
}

bool TerrainMaterials::ReloadSet(std::string& error)
{
	return StartLoad(activeSet, error);
}

bool TerrainMaterials::StartLoad(const std::string& setId, std::string& error)
{
	materialsets::Set set;
	if (!materialsets::ReadSet(texturesRoot, setId, set, error)) {
		std::cout << "[ERROR] TerrainMaterials: " << error << std::endl;
		return false;
	}
	wanted = ++nextTicket;
	pendingSet = setId;
	jobs.push_back({ wanted, std::async(std::launch::async, Load, std::move(set)) });
	return true;
}

void TerrainMaterials::Update()
{
	for (auto it = jobs.begin(); it != jobs.end();) {
		if (it->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
			++it;
			continue;
		}
		std::shared_ptr<Loaded> loaded = it->result.get();
		if (it->ticket == wanted) {
			Install(*loaded);
			pendingSet.clear();
		}
		it = jobs.erase(it);
	}
}

std::vector<std::string> TerrainMaterials::SetIds() const
{
	return materialsets::ListSets(texturesRoot);
}

std::vector<std::string> TerrainMaterials::Names() const
{
	std::vector<std::string> names;
	for (const TerrainMaterial& m : materials) {
		names.push_back(m.name);
	}
	return names;
}

void TerrainMaterials::UploadBlock()
{
	Block block{};
	for (size_t i = 0; i < materials.size(); i++) {
		block.params[i] = glm::vec4(1.0f / materials[i].tileSize, static_cast<float>(materials[i].cliffMaterial), materials[i].grass, 0.0f);
	}
	block.materialCount = static_cast<int>(materials.size());
	block.previewMaterial = previewMaterial;
	block.textureScale = textureScale;
	block.normalStrength = normalStrength;
	block.cliffSlopeStart = glm::radians(cliffSlopeStart);
	block.cliffSlopeEnd = glm::radians(cliffSlopeEnd);
	block.heightInfluence = heightInfluence;
	block.blendDepth = heightBlending ? blendDepth : 0.0f;
	block.triplanarStart = glm::radians(triplanarStart);
	block.triplanarEnd = glm::radians(triplanarEnd);
	block.specularStrength = specularStrength;
	//Off = no second scale, no macro variation and averages so far away they never show
	block.farUvScale = farUvScale;
	block.farUvMix = antiTiling ? farUvMix : 0.0f;
	block.farUvStart = farUvStart;
	block.farUvEnd = farUvEnd;
	block.averageStart = antiTiling ? averageStart : 1.0e30f;
	block.averageEnd = antiTiling ? averageEnd : 2.0e30f;
	block.macroStrength = antiTiling ? macroStrength : 0.0f;
	block.macroSize = macroSize;
	glNamedBufferSubData(blockBuffer, 0, sizeof(Block), &block);
	blockOutdated = false;
}

void TerrainMaterials::Bind()
{
	if (!blockBuffer) {
		return;
	}
	if (blockOutdated) {
		UploadBlock();
	}
	glBindTextureUnit(albedoUnit, albedoArray);
	glBindTextureUnit(detailUnit, detailArray);
	glBindBufferBase(GL_UNIFORM_BUFFER, blockBinding, blockBuffer);
}
