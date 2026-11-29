#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "glm/glm.hpp"
#include "imgui.h"

#include "BiomeEditor.h"
#include "BiomePaint.h"
#include "Camera.h"
#include "ExportPanel.h"
#include "GenerationJob.h"
#include "GeoReference.h"
#include "GpuHeightGenerator.h"
#include "Grid.h"
#include "HeightmapImport.h"
#include "LandCover.h"
#include "MapBiomes.h"
#include "MapEdit.h"
#include "TerrainMaterials.h"
#include "TerrainView.h"
#include "TextureClass.h"
#include "VegetationModels.h"
#include "utilities.h"

//Biomes of the working copy ("Imported map" mode): climate from the terrain in the background, land cover classes,
//painted biomes over the automatic ones, the GPU biome pass and the Biomes tab
class MapBiomesPipeline
{
public:
	struct PaintInput {
		bool pressed = false;
		bool held = false;
		bool invert = false;
		std::optional<glm::vec2> hoverTexel;
		bool brushOn = false;
		bool active = false;
		bool busy = false;
		float deltaTime = 0.0f;
	};

	void Initialize(GpuHeightGenerator* _generator, const TerrainMaterials* _materials, const VegetationModels* models);
	void SetVegetationModels(const VegetationModels* models);

	void OnNewMap();
	void OnMapChanged() { climateStale = true; }
	void OnShadersReloaded() { biomesStale = true; }
	void OnGeoreferenceChanged() { landCoverFilesVersion++; landCoverStale = true; }

	bool On() const { return settings.enabled; }
	bool LandCoverOn() const { return On() && settings.source == mapbiomes::Source::LAND_COVER; }
	//A class map of the map shown exists: the LAND COVER display mode can show it
	bool LandCoverShown(glm::ivec2 mapSize) const
	{
		return LandCoverOn() && classTexture && classTexture->GetWidth() == mapSize.x && classTexture->GetHeight() == mapSize.y;
	}
	bool PaintStrokeActive() const { return paintStroke.has_value(); }
	//Climate, GPU pass or land cover is still pending or running
	bool Pending() const
	{
		return climateStale || biomesStale || climateJob.IsRunning() || (LandCoverOn() && (landCoverStale || landCoverJob.IsRunning()));
	}
	bool ReadyForExport(glm::ivec2 mapSize, const TerrainView& view, bool sculptStrokeActive) const;

	const mapbiomes::Settings& Settings() const { return settings; }
	const biomepaint::Layer& Paint() const { return paint; }
	biomepaint::Layer& PaintMutable() { return paint; }
	const TextureClass* BiomeIds() const { return biomeIds.get(); }
	uint64_t BiomeIdsVersion() const { return biomeIdsVersion; }
	float PaintRadius() const { return paintRadius; }
	void ScalePaintRadius(float wheel);
	ImU32 PaintOutlineColor(bool erase) const;

	//Settings of a new map: from the JSON of a project (empty = defaults for the sea level, keeping the land cover source, files and classes
	//of the previous settings); @return why they were ignored, empty if not
	//@param folderOfProject - folder of the project read (land cover files moved together with it)
	std::string UseSettings(const std::string& json, std::optional<float> seaLevelMetres, TerrainView& view,
		utilities::heightMapMode& displayMode, const std::filesystem::path& folderOfProject = {});
	//Shows another painted layer (undo, a project, 0x0 = nothing painted): the whole layer to the GPU and the biomes again
	void UsePaint(biomepaint::Layer layer, glm::ivec2 mapSize);
	void ApplyForDraw(TerrainView& view, utilities::heightMapMode& displayMode, glm::ivec2 mapSize) const;

	//Takes a finished climate and land cover, starts new ones, runs the GPU pass; called every frame (GL thread)
	//@return true if the GPU biome pass ran and produced new biome ids
	bool Update(uint64_t mapVersion, const HeightField& map, const std::function<HeightField()>& workingMetres, glm::dvec2 pixelMetres,
		float metresPerUnit, std::optional<float> seaLevelMetres, const std::optional<geo::GeoReference>& georeference,
		bool sculptStrokeActive, TerrainView& view);
	//Starts, continues or ends a stroke of the biome brush (GL thread)
	//@return true if the GPU biome pass ran and produced new biome ids
	bool UpdatePaint(const PaintInput& in, const Camera& camera, uint64_t mapVersion, const HeightField& map, glm::dvec2 pixelMetres,
		float metresPerUnit, std::optional<float> seaLevelMetres, TerrainView& view,
		const std::function<void(mapedit::Step)>& pushHistory, const std::function<void()>& markDirty);

	void ImGuiDraw(const HeightField& map, const std::filesystem::path& mapPath, std::optional<float> seaLevelMetres,
		const std::optional<geo::GeoReference>& georeference, bool busy, bool& biomeBrushOn,
		const std::function<void()>& onBiomeBrushActivated, const std::function<void()>& onDirty,
		const std::function<void(std::optional<geo::GeoReference>)>& onGeoreferenceChanged,
		const std::function<void(mapedit::Step)>& onPushHistory, TerrainView& view, utilities::heightMapMode& displayMode);
	void FillExport(ExportPanel::Pack& pack, const TerrainView& view, const TerrainMaterials* terrainMaterials, glm::ivec2 mapSize,
		bool sculptStrokeActive) const;

private:
	struct ClimateResult {
		mapbiomes::ClimateMaps maps;
		uint64_t version = 0;	//mapVersion when the computation started
		double ms = 0.0;
		std::string error;		//the computation failed (out of memory); maps empty
	};

	struct LandCoverResult {
		landcover::ClassMap map;
		uint64_t mapId = 0, filesVersion = 0;	//landCoverMapId and landCoverFilesVersion when it started
		double ms = 0.0;
		std::string error;		//out of memory; map empty
	};

	struct PaintStroke {
		biomepaint::Layer before;	//for the history
		uint8_t slot = 0;			//slot of the biome painted
		bool painted = false;		//a dab changed a texel; a click without one leaves no history step
	};

	void ShowBiomesState(TerrainView& view, utilities::heightMapMode& displayMode);
	bool RunPass(glm::ivec4 region, uint64_t mapVersion, const HeightField& map, glm::dvec2 pixelMetres, float metresPerUnit,
		std::optional<float> seaLevelMetres, TerrainView& view);
	void FinishPaintStroke(std::optional<float> seaLevelMetres, const std::function<void(mapedit::Step)>& pushHistory,
		const std::function<void()>& markDirty);
	void UpdateLandCover(const HeightField& map, const std::optional<geo::GeoReference>& georeference);

	bool ClimateSourceImGui(std::optional<float> seaLevelMetres);
	void LandCoverImGui(const HeightField& map, const std::filesystem::path& mapPath, const std::optional<geo::GeoReference>& georeference,
		const std::function<void()>& onDirty, const std::function<void(std::optional<geo::GeoReference>)>& onGeoreferenceChanged);
	void GeoreferenceImGui(glm::ivec2 mapSize, const std::filesystem::path& mapPath, const std::optional<geo::GeoReference>& georeference,
		const std::function<void(std::optional<geo::GeoReference>)>& onGeoreferenceChanged);
	void PaintImGui(bool busy, std::optional<float> seaLevelMetres, bool& biomeBrushOn,
		const std::function<void()>& onBiomeBrushActivated, const std::function<void(mapedit::Step)>& onPushHistory,
		const std::function<void()>& onDirty, glm::ivec2 mapSize);

	mapbiomes::Settings settings = mapbiomes::Default(std::nullopt);
	BiomeEditor editor;
	const VegetationModels* vegetationModels = nullptr;	//shared (AppServices)
	uint64_t plantModelsListVersion = 0;	//VegetationModels::ListVersion the editor lists the models of
	const TerrainMaterials* terrainMaterialList = nullptr;	//shared (AppServices)
	uint64_t materialsListVersion = 0;	//TerrainMaterials::ListVersion of materialNames
	std::vector<std::string> materialNames;	//in the order of their ids, for the export of the splat map
	GpuHeightGenerator* generator = nullptr;	//shared (AppServices)
	std::unique_ptr<TextureClass> climateTexture;	//GL_RG16F, the last climate computed
	std::unique_ptr<TextureClass> biomeIds;			//GL_R32I; read only for an export or vegetation
	uint64_t biomeIdsVersion = 0;					//mapVersion of the last pass of the biomes
	GenerationJob<ClimateResult> climateJob;
	bool climateStale = false;		//the map, the sea or the climate settings changed: continentalness and mountainousness again
	bool biomesStale = false;		//the biome table, climate, noises or materials changed: the GPU pass again
	double climateMs = 0.0;
	std::string biomeStatus;
	bool biomeStatusIsError = false;
	int biomeNoise = 0;				//noise edited in the Biomes tab: 0 temperature, 1 humidity
	std::vector<std::filesystem::path> biomePresets;
	bool biomePresetsListed = false;
	int biomePreset = 0;

	//Land cover (stage D3)
	GenerationJob<LandCoverResult> landCoverJob;
	std::unique_ptr<TextureClass> classTexture;
	std::vector<landcover::FileStatus> landCoverFiles;	//status of each file of the last class map
	std::array<uint64_t, 256> classCounts{};			//map pixels of each class of the last class map
	bool landCoverStale = false;
	uint64_t landCoverMapId = 0;		//changes with every new map (not with edits)
	uint64_t landCoverFilesVersion = 0;	//changes with the files and the georeference
	double landCoverMs = 0.0;
	std::string landCoverError;

	//Biomes painted over the automatic ones (stage D2)
	biomepaint::Layer paint;
	std::unique_ptr<TextureClass> paintTexture;
	std::optional<PaintStroke> paintStroke;
	std::string paintBiome;			//name of the biome painted, from the table
	float paintRadius = 32.0f;		//map texels
	float paintHardness = 0.5f;
	float paintRate = 2.0f;			//strength (0 to 1) per second at the centre
	uint32_t paintSeed = 0;			//biomepaint::Dab::seed, another one every dab

	//"Take georeference from file..."
	std::filesystem::path geoFile;
	heightmap::FileHeader geoFileHeader;
	int geoCrop[2] = { 0, 0 };
	int geoDownsample = 1;
	std::string geoStatus;
	bool geoStatusError = false;
};
