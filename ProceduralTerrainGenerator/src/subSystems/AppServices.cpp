#include "AppServices.h"

#include <iostream>

#include "GpuErosion.h"
#include "GpuHeightGenerator.h"
#include "ModelSets.h"
#include "TerrainMaterials.h"
#include "VegetationModels.h"
#include "WaterSurface.h"

AppServices::AppServices() = default;

AppServices::~AppServices()
{
	Release();
}

void AppServices::Initialize()
{
	//Without the list the TEXTURED mode has nothing to show, but the rest of the app works
	materials = std::make_unique<TerrainMaterials>();
	if (!materials->Initialize("res/textures/terrain_materials.json", "res/textures/terrain")) {
		std::cout << "[ERROR] Terrain materials not loaded" << std::endl;
	}
	materialNames.clear();
	for (const TerrainMaterial& m : materials->GetMaterials()) {
		materialNames.push_back(m.name);
	}
	//Optional as well: without it there is no vegetation. The model set chosen last time (the Vegetation tab writes it)
	vegetation = std::make_unique<VegetationModels>();
	if (!vegetation->Initialize("res/vegetation", modelsets::ReadSettings(modelsets::settingsFile).modelSet)) {
		std::cout << "[ERROR] Vegetation models not loaded" << std::endl;
	}
}

GpuHeightGenerator* AppServices::Generator()
{
	if (!generator) {
		auto made = std::make_unique<GpuHeightGenerator>();
		if (!made->Initialize()) {
			std::cout << "[ERROR] AppServices: the generation shaders could not be built" << std::endl;
			return nullptr;
		}
		generator = std::move(made);
	}
	return generator.get();
}

GpuErosion* AppServices::Erosion()
{
	if (!erosion) {
		auto made = std::make_unique<GpuErosion>();
		if (!made->Initialize()) {
			std::cout << "[ERROR] AppServices: the erosion shaders could not be built" << std::endl;
			return nullptr;
		}
		erosion = std::move(made);
	}
	return erosion.get();
}

WaterSurface* AppServices::Water()
{
	//Builds its shaders on the first draw
	if (!water) {
		water = std::make_unique<WaterSurface>();
	}
	return water.get();
}

void AppServices::ReleaseCaches()
{
	//The generator keeps only small buffers of its last inputs, so it stays as it is
	if (erosion) {
		erosion->ReleaseBuffers();
	}
	if (water) {
		water->ReleaseSceneCopy();
	}
}

void AppServices::ReloadShaders()
{
	if (generator) {
		generator->ReloadShaders();
	}
	if (erosion) {
		erosion->ReloadShaders();
	}
	if (water) {
		water->ReloadShader();
	}
	if (vegetation) {
		vegetation->ReloadShader();
	}
}

void AppServices::Release()
{
	water.reset();
	erosion.reset();
	generator.reset();
	vegetation.reset();
	materials.reset();
}
