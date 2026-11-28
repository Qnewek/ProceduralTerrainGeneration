#pragma once

#include <optional>

#include "CameraMath.h"
#include "MapProject.h"
#include "RenderContext.h"

class AppServices;
class Camera;

//A mode of the application (Noise heightmap, TerrainGen, Imported map): owns its maps and views, draws the 3D view and
//the mode's parts of the panels. TerrainGenApp keeps all of them and calls the active one through this interface;
//the heavy GPU objects come from AppServices, one of each for all modes
class ITerrainMode {
public:
	virtual ~ITerrainMode() = default;

	//Name on the mode button of the top panel
	virtual const char* Name() const = 0;
	//Builds the views and generates the first map; services lives longer than the mode
	//@return false if the mode cannot work (shaders missing)
	virtual bool Initialize(AppServices& services) = 0;
	//The mode became the active one / stopped being it (OnDeactivate frees what only the active mode needs, AppServices::ReleaseCaches)
	virtual void OnActivate(Camera& camera) { (void)camera; }
	virtual void OnDeactivate() {}

	//Every frame of the active mode, before Draw: installs finished background work and starts the pending one (OpenGL is allowed)
	virtual void Update(RenderContext& context) = 0;
	//Every frame while another mode is active (e.g. a project save that has to finish); nothing by default
	virtual void BackgroundUpdate(RenderContext& context) { (void)context; }
	virtual void Draw(RenderContext& context) = 0;
	//F5: rebuilds the shaders the mode owns (the shared ones are AppServices::ReloadShaders)
	virtual void ReloadShaders() = 0;

	//Parts of the panels: Display tab, right panel (the mode's own tabs), Saving tab, Output panel
	virtual void ImGuiDisplay() = 0;
	virtual void ImGuiRightPanel() = 0;
	virtual void ImGuiSaving() = 0;
	virtual void ImGuiOutput(const Camera& camera) = 0;
	//Presets tab (presets, places, export packs); a mode without one has no such tab
	virtual bool HasPresets() const { return false; }
	virtual void ImGuiPresets(Camera& camera) { (void)camera; }
	//Placement settings shown above the model list in the Vegetation tab; nothing by default
	virtual void ImGuiVegetation() {}
	//Names of maps drawn side by side, over the scene (after the panels); nothing by default
	virtual void ImGuiMapLabels() {}

	//true while the mode shows the 2D map, which has no sky
	virtual bool FlatView() const = 0;
	//Zoom of the 2D map, nullptr in 3D
	virtual cameramath::FlatZoom* FlatViewZoom() = 0;
	//Part of the view has nothing to draw yet (frame metrics)
	virtual bool HoleInView() const { return false; }
	//A map sent to the Imported map mode this frame ("Send map" in Saving), taken once
	virtual std::optional<mapproject::Project> TakeSentMap() { return std::nullopt; }
};
