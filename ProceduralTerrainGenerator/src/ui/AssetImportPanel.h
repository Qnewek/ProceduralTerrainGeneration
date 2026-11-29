#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "AssetImport.h"
#include "GenerationJob.h"

class TerrainMaterials;
class VegetationModels;

//Adding the user's own models and materials from the UI (sections at the end of the Vegetation and Materials tabs): one file into the
//active set, or a whole new set from a folder. Files are copied on a worker (assetimport), then the set is read again or switched to.
class AssetImportPanel
{
public:
	//GL thread, every frame: takes a finished copy and reloads (or switches to) the set it went into
	void Update(VegetationModels& models, TerrainMaterials& materials);
	//"Add models" section of the Vegetation tab
	void ModelsImGui(VegetationModels& models);
	//"Add materials" section of the Materials tab
	void MaterialsImGui(TerrainMaterials& materials);

private:
	//Model chosen with "Add model...", waiting for its name, kind and scale
	struct ModelForm {
		bool open = false;
		std::filesystem::path file{};
		std::string name{};
		int kind = 0;			//index into kinds
		float scale = 1.0f;
	};
	//Material chosen with "Add material...": its maps, name, tile size and cliff material
	struct MaterialForm {
		bool open = false;
		assetimport::MaterialMaps maps{};
		std::string name{};
		float tileSize = 4.0f;
		int cliff = -1;			//material of the active set, -1 = none
	};
	//Folder chosen with "New set from folder..." in the Vegetation tab: a row per model found
	struct ModelSetForm {
		bool open = false;
		std::filesystem::path folder{};
		std::string id{};
		std::string filter{};
		std::vector<std::string> existingIds{};
		std::vector<assetimport::ModelRow> rows{};
		std::map<std::string, std::string> fallback{};	//kind -> name of its stand-in, among the included rows
	};
	//Folder chosen with "New set from folder..." in the Materials tab: a row per material folder found
	struct MaterialSetForm {
		bool open = false;
		std::filesystem::path folder{};
		std::string id{};
		std::vector<std::string> existingIds{};
		std::vector<assetimport::MaterialRow> rows{};
		std::string fallback{};		//name of the fallback material, among the included rows
		int resolution = 0;			//index into resolutions
	};
	//What the worker did
	struct Result {
		enum class Target { MODEL, MATERIAL, MODEL_SET, MATERIAL_SET } target = Target::MODEL;
		bool ok = false;
		std::string error{}, name{}, setId{};
	};

	void ModelFormImGui(VegetationModels& models);
	void MaterialFormImGui(TerrainMaterials& materials);
	void ModelSetImGui(VegetationModels& models);
	void MaterialSetImGui(TerrainMaterials& materials);

	ModelForm modelForm;
	MaterialForm materialForm;
	ModelSetForm modelSetForm;
	MaterialSetForm materialSetForm;
	GenerationJob<Result> job;
	std::string modelMessage, materialMessage;	//last error or success of each tab
	bool modelFailed = false, materialFailed = false;
	std::filesystem::path lastFolder;			//folder of the last chosen file, shown first by the next dialog
};
