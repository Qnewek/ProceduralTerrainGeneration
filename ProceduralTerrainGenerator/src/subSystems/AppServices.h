#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class GpuErosion;
class GpuHeightGenerator;
class TerrainMaterials;
class VegetationModels;
class WaterSurface;

//Heavy GPU objects shared by the modes, one of each: before, every mode held its own generator, erosion and water.
//The materials and the vegetation models are made by Initialize (the app works without them); the generator, the erosion
//and the water are made on first use. ReleaseCaches frees what they keep between calls (OnDeactivate of a mode),
//Release everything (before the OpenGL context goes away). Only for the thread owning the GL context
class AppServices {
public:
	AppServices();
	~AppServices();
	AppServices(const AppServices&) = delete;
	AppServices& operator=(const AppServices&) = delete;

	//Loads the material list and starts loading the vegetation models; a missing list is only reported
	void Initialize();
	//Every frame, before the modes: installs a material set that finished loading (TerrainMaterials::Update) and follows a new list
	//(MaterialNames, the generator's material mapping)
	void Update();

	TerrainMaterials* Materials() { return materials.get(); }
	VegetationModels* Vegetation() { return vegetation.get(); }
	//Names of the terrain materials (id = index), for the material choices of the biome editors
	const std::vector<std::string>& MaterialNames() const { return materialNames; }

	//Made and initialized on the first call; nullptr if its shaders could not be built (asked again on the next call)
	GpuHeightGenerator* Generator();
	GpuErosion* Erosion();
	WaterSurface* Water();

	//Frees the scratch memory the erosion (droplet heights) and the water (copies of the scene) keep between calls, rebuilt by the next
	//call that needs it; the generator keeps its small input buffers
	void ReleaseCaches();
	//Rebuilds the shaders of every made object (F5)
	void ReloadShaders();
	//Destroys all objects; the pointers handed out before are invalid afterwards
	void Release();

private:
	std::unique_ptr<TerrainMaterials> materials;
	std::unique_ptr<VegetationModels> vegetation;
	std::vector<std::string> materialNames;
	uint64_t materialsListVersion = 0;	//TerrainMaterials::ListVersion of materialNames
	std::unique_ptr<GpuHeightGenerator> generator;
	std::unique_ptr<GpuErosion> erosion;
	std::unique_ptr<WaterSurface> water;
};
