#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "glm/glm.hpp"
#include "imgui.h"

#include "ExportPanel.h"
#include "GenerationJob.h"
#include "GpuErosion.h"
#include "HeightmapImport.h"
#include "ITerrainMode.h"
#include "LightSource.h"
#include "MapBiomesPipeline.h"
#include "MapBrushController.h"
#include "MapEdit.h"
#include "MapHydrologyController.h"
#include "MapProject.h"
#include "MapFileBrowser.h"
#include "MapProjectSession.h"
#include "MapVegetationController.h"
#include "TerrainView.h"
#include "WaterSurface.h"
#include "utilities.h"
#include "PanelTabs.h"

class TerrainMaterials;

//"Imported map" mode: a terrain project (mapproject::Project, .ptgmap) holding one working copy of a map, shown on screen,
//and its original. A map comes from a height map file, a project file or another mode; files are read and written on
//background threads, so operations modifying the map can be added as further steps next to loading.
class MapImportSys : public ITerrainMode
{
public:
	MapImportSys() = default;
	~MapImportSys() override = default;
	MapImportSys(const MapImportSys&) = delete;
	MapImportSys& operator=(const MapImportSys&) = delete;

	const char* Name() const override { return "Imported map"; }
	//Takes the shared generator (biomes of the map), erosion, water, materials and vegetation models from services
	bool Initialize(AppServices& _services) override;
	//Frees the shared erosion buffers and the copy of the scene of the water (AppServices::ReleaseCaches)
	void OnDeactivate() override;
	//Every frame while the mode is shown, before Draw: installs a map or a project that finished loading, finishes a save, runs the
	//brushes (at the pace of deltaTime); the camera is moved to look down at a project that was opened or a map that was received
	void Update(RenderContext& context) override { Update(context.camera, true, context.deltaTime); }
	//Every frame while another mode is shown: a save started before leaving the mode (or before closing the window) has to finish;
	//the camera of the other mode is left alone
	void BackgroundUpdate(RenderContext& context) override { Update(context.camera, false, context.deltaTime); }
	//true while the project has changes that are not saved
	bool HasUnsavedChanges() const { return session.HasUnsavedChanges(!map.Empty()); }
	//The "Unsaved changes" question; drawn in every mode, because closing the window asks it too
	void ImGuiModals();
	//The window is being closed while the project has unsaved changes: asks first
	void RequestQuit();
	//@return true once, when the window may close (changes discarded or saved)
	bool TakeQuit();
	//A map sent from another mode (heights in metres) becomes a new project, not saved yet; asks first about unsaved changes
	void Receive(mapproject::Project project);
	//@return true once, when a received map was installed (at once, or after the "Unsaved changes" question): the app shows this mode then
	bool TakeReceived() { return session.TakeReceived(); }

	void Draw(RenderContext& context) override;
	//true while the 2D map is shown instead of the 3D view
	bool FlatView() const override { return renderSettings.map2d; }
	//Zoom of the 2D map for the editor camera, nullptr in 3D
	cameramath::FlatZoom* FlatViewZoom() override { return renderSettings.map2d ? &renderSettings.flatZoom : nullptr; }
	void ReloadShaders() override
	{
		view.ReloadShader(); brushes.ReloadShaders(); vegetation.ReloadShaders();
		biomes.OnShadersReloaded();
	}
	//Right panel: the Project, Edit and Load tabs; also the mouse input of the brushes and their outline on the terrain
	void ImGuiRightPanel() override;
	//Content of the Display tab of the left panel
	void ImGuiDisplay() override;
	//Content of the Saving tab: an export pack of the working copy in metres, with the true pixel size
	void ImGuiSaving() override;
	void ImGuiOutput(const Camera& camera) override;

private:
	//Called every frame: active = the mode is shown (see Update / BackgroundUpdate)
	void Update(Camera& camera, bool active, float deltaTime);

	//Map size and world units of height 1 before the first map
	static constexpr int startSize = 250;
	static constexpr float startHeightScale = 256.0f;
	AppServices* services = nullptr;
	//Material list whose textures the export pack copies; nullptr = none
	const TerrainMaterials* terrainMaterials = nullptr;
	struct LoadResult {
		HeightField map;		//metres / metresPerUnit
		heightmap::ImportInfo info;
		std::filesystem::path path;
		std::string error;
		float metresPerUnit = 1.0f;
		glm::dvec2 pixelMetres{ 1.0 };	//of the loaded map, after downsampling
		double ms = 0.0;
		bool ok = false;
		bool reload = false;	//the loaded file read again with another value range
		uint64_t version = 0;	//mapVersion when the load started
	};

	struct ProjectLoad {
		mapproject::Project project;	//maps already in map units
		float metresPerUnit = 1.0f;
		std::filesystem::path path;
		std::string error;
		double ms = 0.0;
		bool ok = false;
		uint64_t version = 0;	//mapVersion when the load started
	};

	struct SaveResult {
		std::filesystem::path path;
		std::string error;
		uintmax_t bytes = 0;
		double ms = 0.0;
		bool ok = false;
		uint64_t version = 0;	//mapVersion of the saved map
	};

	//Something that replaces the project, done at once or after the user answers the "Unsaved changes" question
	using PendingAction = MapProjectSession::Action;
	using ActionKind = MapProjectSession::ActionKind;
	//Runs the action now if nothing would be lost, otherwise asks first
	void Request(PendingAction action);
	void Run(PendingAction& action);
	void InstallReceived(mapproject::Project& project);

	//Shows a new map (values in map units, metres / metresPerUnit) and clears the history
	void InstallMap(HeightField units, float _metresPerUnit, glm::dvec2 _pixelMetres);
	//Shows a map in map units; the true proportions follow it, the history stays
	void ShowUnits(HeightField units, float _metresPerUnit, glm::dvec2 _pixelMetres);

	//Edits of the working copy (Edit tab)
	struct EditResult {
		HeightField metres;
		std::string label;		//of the history step
		uint64_t version = 0;	//mapVersion when the edit started
		double ms = 0.0;
		std::string error;
	};
	//The working copy in metres
	HeightField WorkingMetres() const;
	//Shows an edited map in metres without a history step: map units again from the largest height of it and of the original, the same
	//vertical exaggeration, a change to save; the original keeps its heights
	void ShowMetres(HeightField metres);
	//An operation finished: before goes to the history, the map and the sea level become the new state
	void ApplyEdit(HeightField metres, std::optional<float> seaLevel, mapedit::Step before);
	//The sea level changed (a history step without a map)
	void SetSeaLevel(std::optional<float> metres, std::optional<float> before);
	//Undo (redo = false) or redo the last step
	void StepHistory(bool redo);
	//Runs an operation on a copy of the working copy in metres on a background thread
	void StartEdit(const std::string& label, std::function<void(HeightField&)> operation);
	void FinishEdit(EditResult& result);
	//The map or the sea level changed: what is computed from them (rivers) is out of date
	//The plants of the old heights are not shown on the new ones (a placement still running is dropped)
	void OnMapChanged() { hydrology.MarkStale(); biomes.OnMapChanged(); vegetation.OnDependenciesChanged(); }
	void PushHistory(mapedit::Step step);
	void SetEditStatus(const std::string& text, bool isError);
	//Content of the Edit tab
	void EditImGui();
	void HistoryImGui();
	//Divides the maps by max(|height|, 1 m) over both; @return that divisor (metresPerUnit)
	static float ToUnits(HeightField& working, HeightField& original);
	bool Busy() const
	{
		return job.IsRunning() || projectJob.IsRunning() || saveJob.IsRunning() || editJob.IsRunning()
			|| brushes.SculptStrokeActive() || biomes.PaintStrokeActive() || vegetation.StrokeActive();
	}

	//Project file
	void SaveProject();
	void SaveProjectAs();
	void StartSaving(const std::filesystem::path& path);
	void OpenProject(const std::filesystem::path& path);
	void BrowseForProject();
	void InstallProject(ProjectLoad& result);
	void FinishSaving(SaveResult& result);
	void RefreshProjects();
	std::filesystem::path ProjectFolder() const;
	std::string ProjectName() const;
	//Content of the Project tab
	void ProjectImGui();
	void SetProjectStatus(const std::string& text, bool isError);

	//@param reload - the loaded file read again with another value range: the project stays, only its map changes
	void StartLoading(const std::filesystem::path& path, bool reload = false);
	void InstallResult(LoadResult& result);
	//Content of the Load tab (MapFileBrowser) and what it asks for
	void LoadImGui();
	PanelTabs importTabs;

	TerrainView view;
	TerrainRenderSettings renderSettings;

	//The loaded map; empty until the first successful load. Values are metres / metresPerUnit, so the display modes see about [-1, 1]
	HeightField map;
	heightmap::ImportInfo mapInfo;
	std::filesystem::path mapPath;
	//Where the pixels of the map lie (from its file, its project or "Take georeference from file"); none = not known
	std::optional<geo::GeoReference> georeference;
	float mapMin = 0.0f, mapMax = 0.0f;
	float metresPerUnit = 64.0f;
	glm::dvec2 pixelMetres{ 1.0 };
	//Height scale showing the map in its true proportions: metresPerUnit * worldUnitsPerTexel / pixel size
	float trueHeightScale = 256.0f;
	double lastLoadMs = 0.0;

	GenerationJob<LoadResult> job;
	GenerationJob<ProjectLoad> projectJob;
	GenerationJob<SaveResult> saveJob;

	//Project state: the map version, unsaved changes, the file and the "Unsaved changes" question
	MapProjectSession session;
	std::string projectSource;			//mapproject::Project::source
	std::string projectGeneration;		//mapproject::Project::generation
	std::optional<float> seaLevelMetres;
	HeightField original;				//map units like map; empty = the same as map
	bool lookDown = false;				//move the camera over the map in the next Update
	char projectFolder[260] = "projects";
	std::vector<std::filesystem::path> projects;
	bool projectsListed = false;
	std::string projectStatus;
	bool projectStatusIsError = false;
	ExportPanel exporter{ "exports" };

	//Edit state
	mapedit::History history{ size_t(1024) << 20 };
	int historyMegabytes = 1024;
	std::string historyNote;		//why the last step is not in the history
	GenerationJob<EditResult> editJob;
	std::string editStatus;
	bool editStatusIsError = false;
	int smoothRadius = 4;
	float smoothStrength = 1.0f;
	float scaleFactor = 1.0f;
	float scaleOffset = 0.0f;		//metres
	float seaBefore = 0.0f;			//sea level when dragging its slider started
	//Erosion on the GPU, in erosion units (mapedit::ErosionScale), run in Update
	GpuErosion* erosion = nullptr;		//shared (AppServices)
	erosion::ErosionConfig erosionConfig = WorldConfig::DefaultWorldErosion();
	bool erodeRequested = false;
	uint32_t erosionRuns = 0;
	//Erodes the working copy now (GL thread)
	void Erode();

	//Sculpt, biome and plant brushes (MapBrushController)
	MapBrushController brushes;
	bool BrushOn() const { return brushes.AnyActive(biomes.On()); }
	float ActiveBrushRadius() const
	{
		return brushes.IsActive(MapBrushController::ActiveBrush::PLANT) ? vegetation.BrushRadiusTexels(pixelMetres.x)
			: brushes.IsActive(MapBrushController::ActiveBrush::BIOME) ? biomes.PaintRadius()
			: brushes.SculptRadius();
	}

	//Rivers and lakes of the working copy (hydrology::ComputeOnMap), computed on a background thread after every change; not carved
	MapHydrologyController hydrology;
	WaterSurface* water = nullptr;		//shared (AppServices)

	//Biomes of the working copy (MapBiomesPipeline)
	MapBiomesPipeline biomes;
	void SetGeoreference(std::optional<geo::GeoReference> reference);

	//Plants of the working copy (MapVegetationController)
	MapVegetationController vegetation;

	//The Load tab: folder, chosen file and its load options
	MapFileBrowser browser;
};
