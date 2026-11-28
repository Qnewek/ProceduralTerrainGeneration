#include "TerrainMaterials.h"

#include <algorithm>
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

	//Loads the maps of one material and packs them; albedo is required, the other maps fall back to neutral values
	//Runs on a worker thread: no OpenGL here
	PackedMaterial LoadMaterial(const std::filesystem::path& folder)
	{
		PackedMaterial packed;
		Image albedo;
		if (!LoadImage(folder / "albedo.jpg", 3, albedo)) {
			packed.error = "no " + (folder / "albedo.jpg").string();
			return packed;
		}
		if (albedo.width != albedo.height) {
			packed.error = "albedo is not square";
			return packed;
		}
		packed.size = albedo.width;
		const size_t texels = static_cast<size_t>(packed.size) * packed.size;

		//A map of another size than the albedo is ignored, like a missing one
		auto load = [&](const char* name, int channels, Image& image) {
			if (!LoadImage(folder / name, channels, image)) {
				return false;
			}
			if (image.width != packed.size || image.height != packed.size) {
				std::cout << "[ERROR] TerrainMaterials: " << (folder / name).string() << " has another size than the albedo, ignored" << std::endl;
				return false;
			}
			return true;
		};
		Image height, normal, roughness, ao;
		const bool hasHeight = load("height.jpg", 1, height);
		const bool hasNormal = load("normal.jpg", 3, normal);
		const bool hasRoughness = load("roughness.jpg", 1, roughness);
		const bool hasAo = load("ao.jpg", 1, ao);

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

bool TerrainMaterials::Initialize(const std::string& manifestPath, const std::string& textureDir)
{
	textureFolder = textureDir;
	//Cliff materials by name, resolved once the whole list is read
	std::vector<std::string> cliffNames;
	try {
		std::ifstream file(manifestPath);
		if (!file) {
			std::cout << "[ERROR] TerrainMaterials: cannot open " << manifestPath << std::endl;
			return false;
		}
		const nlohmann::json manifest = nlohmann::json::parse(file);
		for (const nlohmann::json& entry : manifest.at("materials")) {
			cliffNames.push_back(entry.value("cliffMaterial", std::string()));
			TerrainMaterial material;
			material.name = entry.at("name").get<std::string>();
			material.asset = entry.at("asset").get<std::string>();
			material.tileSize = entry.value("tileSize", material.tileSize);
			if (entry.contains("fallbackColor")) {
				const std::vector<float> color = entry.at("fallbackColor").get<std::vector<float>>();
				if (color.size() == 3) {
					material.fallbackColor = glm::vec3(color[0], color[1], color[2]);
				}
			}
			material.grass = std::clamp(entry.value("grass", 0.0f), 0.0f, 1.0f);
			material.grassColor = material.fallbackColor;
			if (entry.contains("grassColor")) {
				const std::vector<float> color = entry.at("grassColor").get<std::vector<float>>();
				if (color.size() == 3) {
					material.grassColor = glm::vec3(color[0], color[1], color[2]);
				}
			}
			if (material.tileSize <= 0.0f) {
				std::cout << "[ERROR] TerrainMaterials: material " << material.name << " has tileSize <= 0" << std::endl;
				return false;
			}
			materials.push_back(material);
		}
	}
	catch (const std::exception& e) {
		std::cout << "[ERROR] TerrainMaterials: " << manifestPath << ": " << e.what() << std::endl;
		return false;
	}
	if (materials.empty() || static_cast<int>(materials.size()) > maxMaterials) {
		std::cout << "[ERROR] TerrainMaterials: the list needs 1 to " << maxMaterials << " materials, has " << materials.size() << std::endl;
		materials.clear();
		return false;
	}
	for (size_t i = 0; i < materials.size(); i++) {
		materials[i].cliffMaterial = static_cast<int>(i);
		if (cliffNames[i].empty()) {
			continue;
		}
		const auto found = std::find_if(materials.begin(), materials.end(), [&](const TerrainMaterial& m) { return m.name == cliffNames[i]; });
		if (found == materials.end()) {
			std::cout << "[ERROR] TerrainMaterials: " << materials[i].name << " has an unknown cliff material \"" << cliffNames[i] << "\", ignored" << std::endl;
			continue;
		}
		materials[i].cliffMaterial = static_cast<int>(found - materials.begin());
	}

	//JPEG decoding takes most of the time, so every material decodes on its own thread
	std::vector<std::future<PackedMaterial>> jobs;
	for (const TerrainMaterial& material : materials) {
		const std::filesystem::path folder = std::filesystem::path(textureDir) / material.asset;
		jobs.push_back(std::async(std::launch::async, LoadMaterial, folder));
	}
	std::vector<PackedMaterial> packed;
	for (std::future<PackedMaterial>& job : jobs) {
		packed.push_back(job.get());
	}

	//All layers of an array have one size: the size of the first material that loaded
	layerSize = 0;
	for (const PackedMaterial& p : packed) {
		if (p.error.empty()) {
			layerSize = p.size;
			break;
		}
	}
	int loadedCount = 0;
	for (size_t i = 0; i < materials.size(); i++) {
		if (packed[i].error.empty() && packed[i].size != layerSize) {
			packed[i].error = "size " + std::to_string(packed[i].size) + " differs from " + std::to_string(layerSize);
		}
		materials[i].loaded = packed[i].error.empty();
		if (materials[i].loaded) {
			loadedCount++;
		}
		else {
			std::cout << "[LOG] TerrainMaterials: " << materials[i].name << " uses its fallback color (" << packed[i].error << ")" << std::endl;
		}
	}
	if (layerSize == 0) {
		layerSize = 4;	//no textures at all: tiny layers of fallback colors
		std::cout << "[LOG] TerrainMaterials: no terrain textures, run tools/fetch_textures.py to download them" << std::endl;
	}

	const int layers = static_cast<int>(materials.size());
	albedoArray = CreateArray(layerSize, layers);
	detailArray = CreateArray(layerSize, layers);
	for (int i = 0; i < layers; i++) {
		if (!materials[i].loaded) {
			packed[i] = FallbackMaterial(layerSize, materials[i].fallbackColor);
		}
		const PackedMaterial& p = packed[i];
		glTextureSubImage3D(albedoArray, 0, 0, 0, i, layerSize, layerSize, 1, GL_RGBA, GL_UNSIGNED_BYTE, p.albedo.data());
		glTextureSubImage3D(detailArray, 0, 0, 0, i, layerSize, layerSize, 1, GL_RGBA, GL_UNSIGNED_BYTE, p.detail.data());
	}
	glGenerateTextureMipmap(albedoArray);
	glGenerateTextureMipmap(detailArray);

	glCreateBuffers(1, &blockBuffer);
	glNamedBufferStorage(blockBuffer, sizeof(Block), nullptr, GL_DYNAMIC_STORAGE_BIT);
	blockOutdated = true;

	std::cout << "[LOG] TerrainMaterials: " << loadedCount << " of " << layers << " materials loaded, " << layerSize << " px" << std::endl;
	return true;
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
