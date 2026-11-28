#include "MapImportSys.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <iostream>
#include <new>

#include "imgui.h"

#include "AppServices.h"
#include "FileDialog.h"
#include "PathUtf8.h"
#include "Preset.h"
#include "RenderPanels.h"
#include "TerrainMaterials.h"

bool MapImportSys::Initialize(AppServices& _services)
{
	services = &_services;
	renderSettings.heightScale = startHeightScale;
	//Nothing is drawn until a map is loaded, the view only needs a valid starting size
	if (!view.Initialize(startSize, startSize)) {
		return false;
	}
	erosion = services->Erosion();
	water = services->Water();
	if (!erosion || !services->Generator() || !water) {
		return false;
	}
	if (!brushes.Initialize()) {
		return false;
	}
	biomes.Initialize(services->Generator(), services->MaterialNames(), services->Vegetation());
	vegetation.SetModels(services->Vegetation());
	terrainMaterials = services->Materials();
	std::cout << "[LOG] MapImportSys initialized\n";
	return true;
}

void MapImportSys::OnDeactivate()
{
	services->ReleaseCaches();
}

void MapImportSys::Update(Camera& camera, bool active, float deltaTime)
{
	if (std::optional<LoadResult> result = job.TryTake()) {
		InstallResult(*result);
	}
	if (std::optional<ProjectLoad> result = projectJob.TryTake()) {
		InstallProject(*result);
	}
	if (std::optional<SaveResult> result = saveJob.TryTake()) {
		FinishSaving(*result);
	}
	if (std::optional<EditResult> result = editJob.TryTake()) {
		FinishEdit(*result);
	}
	//Taken every frame, so an Esc or click with another brush does not fire later
	const bool cancel = brushes.TakeCancel();
	const bool pressed = brushes.TakePress();
	if ((brushes.IsActive(MapBrushController::ActiveBrush::PLANT) || vegetation.StrokeActive())
		&& !brushes.SculptStrokeActive() && !biomes.PaintStrokeActive()) {
		vegetation.UpdateBrush(pressed, brushes.Held(), brushes.Invert(), brushes.HoverTexel(),
			brushes.IsActive(MapBrushController::ActiveBrush::PLANT), active, Busy(), camera, map, pixelMetres.x, seaLevelMetres,
			[this](mapedit::Step step) { PushHistory(std::move(step)); },
			[this] { session.MarkDirty(); });
	}
	else if ((brushes.IsActive(MapBrushController::ActiveBrush::BIOME) || biomes.PaintStrokeActive())
		&& !brushes.SculptStrokeActive()) {
		const MapBiomesPipeline::PaintInput in{
			pressed, brushes.Held(), brushes.Invert(), brushes.HoverTexel(),
			brushes.IsActive(MapBrushController::ActiveBrush::BIOME), active, Busy(), deltaTime
		};
		if (biomes.UpdatePaint(in, camera, session.MapVersion(), map, pixelMetres, metresPerUnit, seaLevelMetres, view,
			[this](mapedit::Step step) { PushHistory(std::move(step)); },
			[this] { session.MarkDirty(); })) {
			vegetation.OnDependenciesChanged();
		}
	}
	else {
		brushes.UpdateSculpt(pressed, cancel, camera, active, Busy(), deltaTime, map, mapMin, mapMax, metresPerUnit, view,
			[this](HeightField&& metres, const std::string& label) {
				ApplyEdit(std::move(metres), seaLevelMetres, { label, WorkingMetres(), seaLevelMetres });
			},
			[this](const std::string& text, bool isError) { SetEditStatus(text, isError); });
	}
	if (erodeRequested) {
		erodeRequested = false;
		Erode();
	}
	if (hydrology.Update(session.MapVersion(), !map.Empty(), [this] { return WorkingMetres(); }, pixelMetres.x, seaLevelMetres, metresPerUnit)) {
		//Nothing stands in the new water
		vegetation.OnDependenciesChanged();
	}
	if (biomes.Update(session.MapVersion(), map, [this] { return WorkingMetres(); }, pixelMetres, metresPerUnit, seaLevelMetres, georeference,
		brushes.SculptStrokeActive(), view)) {
		vegetation.OnDependenciesChanged();
	}
	vegetation.Update(map, pixelMetres.x, metresPerUnit, seaLevelMetres, session.MapVersion(), Busy(), biomes.On(), biomes.Pending(),
		biomes.BiomeIds(), biomes.BiomeIdsVersion(), biomes.Settings(), hydrology.On(), hydrology.Current(), hydrology.Network(), view);
	//Meshes of an export are written in the background; the Saving tab may be closed
	exporter.Update();
	if (lookDown && active && !map.Empty()) {
		lookDown = false;
		TerrainView::LookDownAtMap(camera, renderSettings, glm::ivec2(0), glm::ivec2(map.GetWidth(), map.GetHeight()));
	}
}

float MapImportSys::ToUnits(HeightField& working, HeightField& original)
{
	float largest = 1.0f;
	for (const HeightField* m : { &working, &original }) {
		for (size_t i = 0; i < m->Size(); i++) {
			largest = std::max(largest, std::abs((*m)[i]));
		}
	}
	for (HeightField* m : { &working, &original }) {
		for (size_t i = 0; i < m->Size(); i++) {
			(*m)[i] /= largest;
		}
	}
	return largest;
}

void MapImportSys::InstallMap(HeightField units, float _metresPerUnit, glm::dvec2 _pixelMetres)
{
	//The network of the previous map would be drawn over the new one until its own is computed
	hydrology.Reset();
	erodeRequested = false;
	//Busy() keeps a new map away while a stroke runs; if one came anyway, its heights belong to the old map
	brushes.Reset();
	ShowUnits(std::move(units), _metresPerUnit, _pixelMetres);
	biomes.OnNewMap();
	vegetation.OnNewMap();
	history.Clear();
	historyNote.clear();
	editStatus.clear();
	OnMapChanged();
}

void MapImportSys::ShowUnits(HeightField units, float _metresPerUnit, glm::dvec2 _pixelMetres)
{
	map = std::move(units);
	metresPerUnit = _metresPerUnit;
	pixelMetres = _pixelMetres;
	auto [lowest, highest] = std::minmax_element(map.Data(), map.Data() + map.Size());
	mapMin = *lowest;
	mapMax = *highest;
	//Height 1 = metresPerUnit metres; a texel = worldUnitsPerTexel world units = pixelMetres metres
	trueHeightScale = static_cast<float>(metresPerUnit * TerrainView::worldUnitsPerTexel / pixelMetres.x);
	renderSettings.heightScale = trueHeightScale;
	vegetation.OnMapShown(pixelMetres.x);

	view.Resize(map.GetWidth(), map.GetHeight());
	view.SetLayer(TerrainView::Layer::TERRAIN, map);
	session.NewMapVersion();
	//The water of the network shown until the new one comes keeps its metres in the new map units
	hydrology.ReuploadWater(metresPerUnit);
}

std::string MapImportSys::ProjectName() const
{
	return session.Name();
}

void MapImportSys::SetProjectStatus(const std::string& text, bool isError)
{
	projectStatus = text;
	projectStatusIsError = isError;
}

void MapImportSys::SaveProject()
{
	if (session.Path().empty()) {
		SaveProjectAs();
	}
	else {
		StartSaving(session.Path());
	}
}

void MapImportSys::SaveProjectAs()
{
	if (map.Empty()) {
		return;
	}
	if (Busy()) {
		SetProjectStatus("Wait for the current save or load to finish", true);
		return;
	}
	const std::filesystem::path& projectPath = session.Path();
	if (projectPath.empty()) {
		//The dialog ignores a folder that does not exist yet and opens anywhere; the project list reads this folder
		std::error_code ec;
		std::filesystem::create_directories(ProjectFolder(), ec);
	}
	std::string dialogError;
	const std::optional<std::filesystem::path> file = SaveFileDialog(L"Terrain project (*.ptgmap)\0*.ptgmap\0", L"ptgmap",
		projectPath.empty() ? ProjectFolder() : projectPath.parent_path(), session.SuggestedName(), dialogError);
	if (!file) {
		if (!dialogError.empty()) {
			SetProjectStatus(dialogError, true);
		}
		return;
	}
	StartSaving(mapproject::WithExtension(*file));
}

void MapImportSys::StartSaving(const std::filesystem::path& path)
{
	if (map.Empty()) {
		return;
	}
	if (Busy()) {
		SetProjectStatus("Wait for the current save or load to finish", true);
		return;
	}
	try {
		mapproject::Project project;
		project.working = map;
		project.original = original;
		project.pixelMetres = pixelMetres;
		project.seaLevel = seaLevelMetres;
		project.source = projectSource;
		project.generation = projectGeneration;
		project.verticalExaggeration = renderSettings.heightScale / trueHeightScale;
		project.rivers = preset::RiversJson(hydrology.Config());
		project.biomes = mapbiomes::ToJson(biomes.Settings(), path.parent_path());
		if (!biomes.Paint().texels.empty()) {
			project.paint = biomes.Paint();
		}
		project.georeference = georeference;
		project.vegetation = vegetation.Settings();
		project.placedPlants = vegetation.Placed();
		const float unit = metresPerUnit;
		const uint64_t version = session.MapVersion();
		saveJob.Start([project = std::move(project), path, unit, version](const auto& cancel) mutable {
			SaveResult result;
			result.path = path;
			result.version = version;
			auto start = std::chrono::steady_clock::now();
			//An exception would come back in future.get() on the main thread and end the app
			try {
				for (HeightField* m : { &project.working, &project.original }) {
					for (size_t i = 0; i < m->Size(); i++) {
						(*m)[i] *= unit;
					}
				}
				result.ok = mapproject::Save(path, project, result.error, cancel.get());
			}
			catch (const std::bad_alloc&) {
				result.ok = false;
				result.error = "Not enough memory to save the project";
			}
			catch (const std::exception& e) {
				result.ok = false;
				result.error = e.what();
			}
			if (result.ok) {
				std::error_code ec;
				result.bytes = std::filesystem::file_size(path, ec);
			}
			result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			return result;
		});
		SetProjectStatus("Saving " + platform::FileNameUtf8(path) + "...", false);
	}
	catch (const std::bad_alloc&) {
		SetProjectStatus("Could not save " + platform::FileNameUtf8(path) + ": not enough memory", true);
		session.SaveNotStarted("");
	}
	catch (const std::exception& e) {
		SetProjectStatus("Could not save " + platform::FileNameUtf8(path) + ": " + e.what(), true);
		session.SaveNotStarted("");
	}
}

void MapImportSys::FinishSaving(SaveResult& result)
{
	if (!result.ok) {
		//The project keeps its changes and its previous file; what the save was for does not happen (it would lose the changes):
		//the question comes back with the reason, in any mode
		SetProjectStatus("Could not save " + platform::FileNameUtf8(result.path) + ": " + result.error, true);
		session.SaveFinished(false, result.path, result.version, projectStatus);
		return;
	}
	char text[128];
	std::snprintf(text, sizeof(text), " (%.1f MB in %.0f ms)", static_cast<double>(result.bytes) / (1024.0 * 1024.0), result.ms);
	SetProjectStatus("Saved " + platform::FileNameUtf8(result.path) + text, false);
	std::cout << "[LOG] Project saved: " << platform::FileNameUtf8(result.path) << text << "\n";
	projectsListed = false;
	//Another map shown during the save is a different project, still not saved
	if (std::optional<PendingAction> action = session.SaveFinished(true, result.path, result.version, projectStatus)) {
		Request(std::move(*action));
	}
}

void MapImportSys::Request(PendingAction action)
{
	//A newer request replaces one still waiting for the answer
	if (std::optional<PendingAction> now = session.Request(std::move(action), !map.Empty())) {
		Run(*now);
	}
}

void MapImportSys::Run(PendingAction& action)
{
	switch (action.kind) {
	case ActionKind::OPEN:
		OpenProject(action.path);
		break;
	case ActionKind::LOAD:
		StartLoading(action.path);
		break;
	case ActionKind::RECEIVE:
		if (action.received) {
			InstallReceived(*action.received);
		}
		break;
	case ActionKind::QUIT:
		session.ApproveQuit();
		break;
	}
}

void MapImportSys::Receive(mapproject::Project project)
{
	PendingAction action;
	action.kind = ActionKind::RECEIVE;
	action.received = std::move(project);
	Request(std::move(action));
}

void MapImportSys::InstallReceived(mapproject::Project& project)
{
	if (project.working.Empty()) {
		return;
	}
	//Shown at once, also while a file is loading or a project saving: their results see the new map version
	HeightField noOriginal;
	const float unit = ToUnits(project.working, noOriginal);
	InstallMap(std::move(project.working), unit, project.pixelMetres);
	session.MarkReceived();
	original = HeightField();
	projectSource = project.source;
	projectGeneration = project.generation;
	seaLevelMetres = project.seaLevel;
	//A generated map lies nowhere on Earth
	georeference.reset();
	if (const std::string biomeError = biomes.UseSettings(project.biomes, seaLevelMetres, view, renderSettings.displayMode); !biomeError.empty()) {
		SetProjectStatus("Biome settings of the map ignored: " + biomeError, true);
	}
	//A new project, not saved yet, named after the source of the map
	session.SetUnsaved(MapProjectSession::SuggestedNameOf(project.source), true);
	mapPath.clear();
	mapInfo = heightmap::ImportInfo();
	mapInfo.bitsPerSample = 32;
	mapInfo.floatingPoint = true;
	mapInfo.metres = true;
	lastLoadMs = 0.0;
	lookDown = true;
	SetProjectStatus("Received: " + project.source, false);
}

void MapImportSys::RequestQuit()
{
	//Closing again while the save asked for by the question is running: it closes the window when it is done
	if (session.QuitAfterSave()) {
		return;
	}
	PendingAction action;
	action.kind = ActionKind::QUIT;
	Request(std::move(action));
}

bool MapImportSys::TakeQuit()
{
	return session.TakeQuit();
}

void MapImportSys::ImGuiModals()
{
	const char* title = "Unsaved changes";
	//A save asked for by the question may take seconds and the Project tab may not be shown: say so over the scene
	if (session.SavingForQuestion() && saveJob.IsRunning()) {
		ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
		ImGui::Begin("##savingProject", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
			ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
		ImGui::TextUnformatted(projectStatus.c_str());
		ImGui::End();
	}
	if (session.TakeOpenQuestion()) {
		ImGui::OpenPopup(title);
	}
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}
	const char* what = "";
	if (const std::optional<PendingAction>& pending = session.Pending()) {
		switch (pending->kind) {
		case ActionKind::OPEN: what = "opening another project"; break;
		case ActionKind::LOAD: what = "loading another map"; break;
		case ActionKind::RECEIVE: what = "taking the map sent from another mode"; break;
		case ActionKind::QUIT: what = "closing the application"; break;
		}
	}
	ImGui::Text("The project %s has changes that are not saved.", ProjectName().c_str());
	ImGui::Text("Save them before %s?", what);
	if (!session.QuestionError().empty()) {
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
		ImGui::TextWrapped("%s", session.QuestionError().c_str());
		ImGui::PopStyleColor();
	}
	if (ImGui::Button("Save")) {
		session.SaveFirst();
		ImGui::CloseCurrentPopup();
		//A project without a file asks where to save it: cancelling that cancels the action too
		SetProjectStatus("", false);
		SaveProject();
		if (!saveJob.IsRunning()) {
			//A save that could not start (busy, dialog failed) asks again with the reason
			session.SaveNotStarted(projectStatusIsError ? projectStatus : std::string());
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("Discard")) {
		ImGui::CloseCurrentPopup();
		if (std::optional<PendingAction> action = session.Discard()) {
			Run(*action);
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
		session.Cancel();
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void MapImportSys::OpenProject(const std::filesystem::path& path)
{
	if (Busy()) {
		SetProjectStatus("Wait for the current save or load to finish", true);
		return;
	}
	const uint64_t version = session.MapVersion();
	projectJob.Start([path, version](const auto& cancel) {
		ProjectLoad result;
		result.path = path;
		result.version = version;
		auto start = std::chrono::steady_clock::now();
		try {
			result.ok = mapproject::Load(path, result.project, result.error, cancel.get());
			if (result.ok) {
				result.metresPerUnit = ToUnits(result.project.working, result.project.original);
			}
		}
		catch (const std::bad_alloc&) {
			result.ok = false;
			result.error = "Not enough memory to open the project";
		}
		catch (const std::exception& e) {
			result.ok = false;
			result.error = e.what();
		}
		result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		return result;
	});
	SetProjectStatus("Opening " + platform::FileNameUtf8(path) + "...", false);
}

void MapImportSys::InstallProject(ProjectLoad& result)
{
	if (!result.ok) {
		//The current map and project stay
		SetProjectStatus("Could not open " + platform::FileNameUtf8(result.path) + ": " + result.error, true);
		return;
	}
	if (result.version != session.MapVersion()) {
		SetProjectStatus("Dropped " + platform::FileNameUtf8(result.path) + ": another map was shown while it was opening", true);
		return;
	}
	mapproject::Project& project = result.project;
	InstallMap(std::move(project.working), result.metresPerUnit, project.pixelMetres);
	original = std::move(project.original);
	renderSettings.heightScale = trueHeightScale * project.verticalExaggeration;
	//The project is this file, nothing to save
	session.SetFile(result.path);
	projectSource = project.source;
	projectGeneration = project.generation;
	seaLevelMetres = project.seaLevel;
	georeference = project.georeference;
	vegetation.SetSettings(project.vegetation);
	vegetation.SetPlaced(std::move(project.placedPlants));
	mapPath = result.path;
	mapInfo = heightmap::ImportInfo();
	mapInfo.bitsPerSample = 32;
	mapInfo.floatingPoint = true;
	mapInfo.metres = true;
	lastLoadMs = result.ms;
	lookDown = true;
	SetProjectStatus("Opened " + platform::FileNameUtf8(result.path), false);
	//River settings of the project (none in version 1: rivers off)
	rivers::RiverConfig parsedRivers;
	if (!project.rivers.empty()) {
		std::string riverError;
		if (!preset::RiversFromJson(project.rivers, parsedRivers, riverError)) {
			SetProjectStatus("Opened " + platform::FileNameUtf8(result.path) + "; river settings ignored: " + riverError, true);
		}
	}
	hydrology.SetConfig(parsedRivers);
	//Biome settings of the project (none before version 3: biomes off); land cover files beside the project when moved with it
	if (const std::string biomeError = biomes.UseSettings(project.biomes, seaLevelMetres, view, renderSettings.displayMode, session.Path().parent_path()); !biomeError.empty()) {
		SetProjectStatus("Opened " + platform::FileNameUtf8(result.path) + "; biome settings ignored: " + biomeError, true);
	}
	//Painted biomes of the project (version 4)
	if (!project.paint.texels.empty()) {
		if (project.paint.width == map.GetWidth() && project.paint.height == map.GetHeight()) {
			biomes.UsePaint(std::move(project.paint), glm::ivec2(map.GetWidth(), map.GetHeight()));
		}
		else {
			SetProjectStatus("Opened " + platform::FileNameUtf8(result.path) + "; painted biomes of another size ignored", true);
		}
	}
}

std::filesystem::path MapImportSys::ProjectFolder() const
{
	return platform::FromUtf8(projectFolder);
}

void MapImportSys::RefreshProjects()
{
	projects = mapproject::ListProjects(ProjectFolder());
	projectsListed = true;
}

void MapImportSys::BrowseForProject()
{
	std::string dialogError;
	const std::optional<std::filesystem::path> file = OpenFileDialog(L"Terrain project (*.ptgmap)\0*.ptgmap\0", ProjectFolder(), dialogError);
	if (!file) {
		if (!dialogError.empty()) {
			SetProjectStatus(dialogError, true);
		}
		return;
	}
	Request({ ActionKind::OPEN, *file, std::nullopt });
}

void MapImportSys::ProjectImGui()
{
	if (!projectsListed) {
		RefreshProjects();
	}
	const bool busy = Busy();
	ImGui::Text("Project: %s%s", ProjectName().c_str(), HasUnsavedChanges() ? " *" : "");
	if (!projectSource.empty()) {
		ImGui::TextWrapped("Source: %s", projectSource.c_str());
	}

	ImGui::BeginDisabled(busy);
	if (ImGui::Button("Open...")) {
		BrowseForProject();
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(map.Empty());
	if (ImGui::Button("Save")) {
		SaveProject();
	}
	ImGui::SameLine();
	if (ImGui::Button("Save as...")) {
		SaveProjectAs();
	}
	ImGui::EndDisabled();
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Ctrl+S saves the project");

	if (!projectStatus.empty()) {
		if (projectStatusIsError) {
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
		}
		ImGui::TextWrapped("%s", projectStatus.c_str());
		if (projectStatusIsError) {
			ImGui::PopStyleColor();
		}
	}

	ImGui::SeparatorText("Projects in folder");
	if (ImGui::InputText("Folder##projects", projectFolder, sizeof(projectFolder))) {
		RefreshProjects();
	}
	if (ImGui::Button("Refresh list##projects")) {
		RefreshProjects();
	}
	if (projects.empty()) {
		ImGui::TextWrapped("No projects (.ptgmap) in this folder.");
	}
	else if (ImGui::BeginListBox("##projects", ImVec2(-FLT_MIN, 0.0f))) {
		for (const std::filesystem::path& file : projects) {
			const bool current = file == session.Path();
			ImGui::Selectable(platform::FileNameUtf8(file).c_str(), current, ImGuiSelectableFlags_AllowDoubleClick);
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !busy) {
				Request({ ActionKind::OPEN, file, std::nullopt });
			}
		}
		ImGui::EndListBox();
	}
	ImGui::TextDisabled("Double click opens a project.");
}

void MapImportSys::StartLoading(const std::filesystem::path& path, bool reload)
{
	if (Busy()) {
		browser.SetError("Wait for the current save or load to finish");
		return;
	}
	browser.SetError("");
	const MapFileBrowser::LoadOptions load = browser.OptionsFor(path);
	const heightmap::ImportOptions options = load.import;
	const bool custom = load.custom;
	const float rangeUnit = load.rangeMetresPerUnit;
	const double pixel = load.pixelMetres;
	const uint64_t version = session.MapVersion();
	job.Start([path, options, custom, rangeUnit, pixel, reload, version]() {
		LoadResult result;
		result.path = path;
		result.reload = reload;
		result.version = version;
		auto start = std::chrono::steady_clock::now();
		//An exception would come back in future.get() on the main thread and end the app
		try {
			result.ok = heightmap::Import(path, options, result.map, result.info, result.error);
		}
		catch (const std::bad_alloc&) {
			result.ok = false;
			result.error = "Not enough memory to read the file: choose a smaller area";
		}
		catch (const std::exception& e) {
			result.ok = false;
			result.error = e.what();
		}
		if (result.ok) {
			if (result.info.metres || custom) {
				//Metres become about [-1, 1], the range the display modes and the culling of the view expect
				auto [lowest, highest] = std::minmax_element(result.map.Data(), result.map.Data() + result.map.Size());
				result.metresPerUnit = std::max({ std::abs(*lowest), std::abs(*highest), 1.0f });
				for (size_t i = 0; i < result.map.Size(); i++) {
					result.map[i] /= result.metresPerUnit;
				}
			}
			else {
				result.metresPerUnit = rangeUnit;
			}
			result.pixelMetres = glm::dvec2(pixel);
		}
		result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		return result;
	});
}

void MapImportSys::InstallResult(LoadResult& result)
{
	if (!result.ok) {
		//The previously loaded map stays on screen
		browser.SetError(platform::FileNameUtf8(result.path) + ": " + result.error);
		return;
	}
	if (result.version != session.MapVersion()) {
		browser.SetError("Dropped " + platform::FileNameUtf8(result.path) + ": another map was shown while it was loading");
		return;
	}
	mapInfo = result.info;
	mapPath = result.path;
	//The same file again at the same size keeps the georeference the user may have set (system chosen, taken from another file)
	const bool sameArea = result.reload && result.map.GetWidth() == map.GetWidth() && result.map.GetHeight() == map.GetHeight();
	if (!sameArea || !georeference) {
		georeference = result.info.georeference;
	}
	lastLoadMs = result.ms;
	//The same file again (another value range): the painting stays when the size does
	biomepaint::Layer keptPaint;
	//The plants put by hand too: in metres, they stay where they stood (ones off a smaller map are kept, not drawn)
	placedplants::Layer keptPlants;
	//And the vertical exaggeration: InstallMap shows the new map in its true proportions
	const float keptExaggeration = renderSettings.heightScale / trueHeightScale;
	if (result.reload) {
		keptPaint = std::move(biomes.PaintMutable());
		keptPlants = std::move(vegetation.PlacedMutable());
	}
	InstallMap(std::move(result.map), result.metresPerUnit, result.pixelMetres);
	if (result.reload && std::isfinite(keptExaggeration) && keptExaggeration > 0.0f) {
		renderSettings.heightScale = trueHeightScale * keptExaggeration;
	}
	if (!keptPaint.texels.empty() && keptPaint.width == map.GetWidth() && keptPaint.height == map.GetHeight()) {
		biomes.UsePaint(std::move(keptPaint), glm::ivec2(map.GetWidth(), map.GetHeight()));
	}
	if (!keptPlants.plants.empty()) {
		vegetation.SetPlaced(std::move(keptPlants));
	}
	original = HeightField();
	session.MarkDirty();
	if (!result.reload) {
		//A new project, not saved yet, named after the file
		session.SetUnsaved(platform::StemUtf8(result.path), true);
		projectSource = platform::FileNameUtf8(result.path);
		projectGeneration.clear();
		seaLevelMetres.reset();
		biomes.UseSettings(std::string(), seaLevelMetres, view, renderSettings.displayMode);
	}
}

void MapImportSys::Draw(RenderContext& context)
{
	Renderer& renderer = context.renderer;
	Camera& camera = context.camera;
	LightSource& light = context.light;
	//A stroke may paint above 1.5 map units (the units change only after it); the culling has to keep those patches
	renderSettings.heightBound = brushes.HeightBound();
	biomes.ApplyForDraw(view, renderSettings.displayMode, glm::ivec2(map.GetWidth(), map.GetHeight()));
	view.Draw(renderer, camera, light, renderSettings);
	//Before the water, which writes no depth anyway, and before the plants: the depth under the cursor is the terrain
	const bool anyStroke = brushes.SculptStrokeActive() || biomes.PaintStrokeActive() || vegetation.StrokeActive();
	brushes.PickUnderCursor(camera, light, renderSettings, view, map, BrushOn(), anyStroke, ActiveBrushRadius());
	vegetation.Draw(camera, light, renderSettings, view, map, pixelMetres.x);
	const RiverMap* rivers = hydrology.MapForDraw();
	const TextureClass* height = view.GetLayerTexture(TerrainView::Layer::TERRAIN);
	if (map.Empty() || !height || (!seaLevelMetres && !rivers)) {
		return;
	}
	//Water last: it reads a copy of everything drawn before
	const glm::vec2 size(view.GetWorldWidth(), view.GetWorldHeight());
	//World XZ of map position (0, 0), where the river network lies: the centre of texel (0, 0)
	const glm::vec2 worldTexelOrigin = (-glm::vec2(view.GetMapWidth(), view.GetMapHeight()) * 0.5f + 0.5f) * TerrainView::worldUnitsPerTexel;
	//Without a sea its surface lies under the whole map, hidden by the terrain
	const float sea = seaLevelMetres ? *seaLevelMetres / metresPerUnit : mapMin - 1.0f;
	water->DrawMap(*height, view.GetWorldCorner(), size, worldTexelOrigin, camera, light, renderSettings, sea * renderSettings.heightScale,
		view.GetFlatViewMin(), view.GetFlatViewMax(), rivers);
}

void MapImportSys::SetGeoreference(std::optional<geo::GeoReference> reference)
{
	georeference = reference;
	session.MarkDirty();
	biomes.OnGeoreferenceChanged();
}

void MapImportSys::ImGuiRightPanel()
{
	vegetation.DrawPlacedDotsImGui(FlatView());
	const bool brushOn = BrushOn();
	const float wheel = brushes.CaptureInput(brushOn);
	if (wheel != 0.0f) {
		if (brushes.IsActive(MapBrushController::ActiveBrush::PLANT)) {
			vegetation.ScaleBrushRadius(wheel);
		}
		else if (brushes.IsActive(MapBrushController::ActiveBrush::BIOME)) {
			biomes.ScalePaintRadius(wheel);
		}
	}
	const ImU32 outlineColor = brushes.IsActive(MapBrushController::ActiveBrush::PLANT)
		? (brushes.Invert() ? IM_COL32(200, 200, 200, 230) : IM_COL32(90, 220, 90, 230))
		: brushes.IsActive(MapBrushController::ActiveBrush::BIOME)
		? biomes.PaintOutlineColor(brushes.Invert())
		: brushes.SculptOutlineColor();
	brushes.DrawOutline(brushOn, outlineColor);
	//Ctrl+S anywhere in this mode, unless a text field takes the keys
	if (!ImGui::GetIO().WantTextInput && !map.Empty()) {
		if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
			SaveProject();
		}
		//Undo and redo; not while an operation, a load or a save runs
		if (!Busy()) {
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) {
				StepHistory(false);
			}
			else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) {
				StepHistory(true);
			}
		}
	}
	const PanelTabs::Tab tabs[] = {
		{ "Project", [this] { ProjectImGui(); } },
		{ "Edit", [this] { EditImGui(); } },
		{ "Biomes", [this] {
			bool biomeBrushOn = brushes.IsActive(MapBrushController::ActiveBrush::BIOME);
			biomes.ImGuiDraw(map, mapPath, seaLevelMetres, georeference, Busy(), biomeBrushOn,
				[this] { brushes.SetActive(MapBrushController::ActiveBrush::BIOME); },
				[this] { session.MarkDirty(); },
				[this](std::optional<geo::GeoReference> ref) { SetGeoreference(ref); },
				[this](mapedit::Step step) { PushHistory(std::move(step)); },
				view, renderSettings.displayMode);
			if (!biomeBrushOn && brushes.IsActive(MapBrushController::ActiveBrush::BIOME)) {
				brushes.SetActive(MapBrushController::ActiveBrush::NONE);
			}
		} },
		{ "Vegetation", [this] {
			bool plantBrushOn = brushes.IsActive(MapBrushController::ActiveBrush::PLANT);
			vegetation.ImGuiDraw(map, pixelMetres.x, biomes.On(), Busy(), plantBrushOn, seaLevelMetres,
				[this] { brushes.SetActive(MapBrushController::ActiveBrush::PLANT); },
				[this](mapedit::Step step) { PushHistory(std::move(step)); },
				[this] { session.MarkDirty(); });
			if (!plantBrushOn && brushes.IsActive(MapBrushController::ActiveBrush::PLANT)) {
				brushes.SetActive(MapBrushController::ActiveBrush::NONE);
			}
		} },
		{ "Load", [this] { LoadImGui(); } },
	};
	importTabs.Draw("import", tabs);
}

void MapImportSys::LoadImGui()
{
	const bool edited = !original.Empty() || history.CanUndo();
	switch (browser.ImGuiDraw(Busy(), mapPath, edited)) {
	case MapFileBrowser::Request::NONE:
		break;
	case MapFileBrowser::Request::LOAD:
		Request({ ActionKind::LOAD, browser.Selected(), std::nullopt });
		break;
	case MapFileBrowser::Request::RELOAD:
		StartLoading(browser.Selected(), true);
		break;
	}
}

void MapImportSys::ImGuiDisplay()
{
	TerrainRenderSettings& s = renderSettings;
	//Biome colors exist only with biomes on (Biomes tab); a file has no infinite generation
	//Around the true proportions of the map too (a flat DEM of 90 m pixels has a true scale of about 2)
	const glm::ivec2 mapSize(map.GetWidth(), map.GetHeight());
	const glm::vec2 heightScaleRange = map.Empty() ? glm::vec2(16.0f, 4096.0f)
		: glm::vec2(std::min(16.0f, trueHeightScale / 16.0f), std::max(4096.0f, trueHeightScale * 16.0f));
	if (utilities::DisplayModeImGui(s.modelScale, s.topoStep, s.topoBandWidth, s.heightScale, s.displayMode, s.wireFrame, s.map2d, s.flatZoom, nullptr,
		biomes.LandCoverShown(mapSize), heightScaleRange)) {
		if (s.displayMode == utilities::heightMapMode::BIOMES && !biomes.On()) {
			s.displayMode = utilities::heightMapMode::GREYSCALE;
		}
	}
	if (!map.Empty()) {
		ImGui::Text("Vertical exaggeration: x%.2f", s.heightScale / trueHeightScale);
		ImGui::SameLine();
		if (ImGui::Button("True proportions")) {
			s.heightScale = trueHeightScale;
		}
	}
	utilities::TerrainDetailImGui(s.tessPixels);
	RenderPanels::WaterSettings(*water);
}

void MapImportSys::ImGuiSaving()
{
	if (map.Empty()) {
		ImGui::TextWrapped("Load a map or open a project first.");
		return;
	}
	ExportPanel::Pack pack;
	pack.mode = "Imported map";
	//Map units are metres / metresPerUnit with metresPerUnit = the largest |height|, so they never leave [-1, 1]
	pack.range = heightmap::noiseRange;
	pack.metresPerUnit = metresPerUnit;
	pack.metresPerTexel = static_cast<float>(pixelMetres.x);
	if (seaLevelMetres) {
		pack.seaLevel = *seaLevelMetres / metresPerUnit;
	}
	const std::string generation = projectGeneration;
	pack.generation = [generation] { return generation; };
	pack.heightmaps = { { map.GetWidth(), map.GetHeight(), "", [this] { return map; } } };
	//Material and biome maps of the last GPU pass, when it was made for this map
	const glm::ivec2 mapSize(map.GetWidth(), map.GetHeight());
	biomes.FillExport(pack, view, terrainMaterials, mapSize, brushes.SculptStrokeActive());
	//Plants as shown: the automatic ones with the same input and limit, the ids of the same pass, slopes from the heights; then the placed ones
	vegetation.FillExport(pack, map, pixelMetres.x, metresPerUnit, seaLevelMetres, biomes.On(),
		biomes.ReadyForExport(mapSize, view, brushes.SculptStrokeActive()), biomes.BiomeIds(), biomes.Settings(),
		hydrology.On(), hydrology.Current(), hydrology.Network());
	hydrology.FillExport(pack, static_cast<float>(pixelMetres.x));
	exporter.ImGuiDraw(pack);
}

void MapImportSys::ImGuiOutput(const Camera&)
{
	if (map.Empty()) {
		ImGui::Text("No map loaded");
		return;
	}
	ImGui::Text("Project: %s%s - %s", ProjectName().c_str(), HasUnsavedChanges() ? " *" : "", projectSource.c_str());
	ImGui::Text("Map: %s (%dx%d, %d-bit%s%s), loaded in %.1f ms", mapPath.empty() ? "-" : platform::FileNameUtf8(mapPath).c_str(), map.GetWidth(), map.GetHeight(),
		mapInfo.bitsPerSample, mapInfo.floatingPoint ? " float" : "", mapInfo.convertedFromColor ? ", color converted to grey" : "", lastLoadMs);
	ImGui::Text("Pixel: %.2f m%s", pixelMetres.x, mapInfo.geographic ? " (from degrees)" : "");
	ImGui::Text("Heights: %.1f to %.1f m", mapMin * metresPerUnit, mapMax * metresPerUnit);
	if (mapInfo.noDataFilled > 0) {
		ImGui::Text("NoData filled: %d", mapInfo.noDataFilled);
	}
}
