#pragma once

#include <string>
#include <vector>

#include "glm/glm.hpp"

#include "CameraMath.h"
#include "DisplayMode.h"
#include "Noise.h"

namespace utilities
{
    //ImGui interface functions
    bool NoiseImGui(noise::NoiseConfigParameters& noiseConfig);
	bool MapSizeImGui(int& width, int& height);
    //@param infGen - infinite generation switch, nullptr hides it in modes without generation
    //@param landCover - LAND_COVER is offered (a class map is shown)
    //@param heightScaleRange - ends of the "Height scale" slider (a map of the real world may have its true scale outside the default)
    //@param flatZoom - zoom of the 2D map, reset by "Fit 2D map"
    bool DisplayModeImGui(float& modelSclae, float& topoStep, float& topoBandWidth, float& heightScale, heightMapMode& m, bool& wireFrame, bool& map2d,
        cameramath::FlatZoom& flatZoom, bool* infGen,
        bool landCover = false, glm::vec2 heightScaleRange = glm::vec2(16.0f, 4096.0f));
	//Slider of the terrain tessellation of the 3D view (pixels per triangle edge)
	void TerrainDetailImGui(float& tessPixels);
	bool ImGuiButtonWrapper(const char* label, bool disabled);
	//Combo of the coordinate systems a map can be placed in (geo::ChoosableSystems); @return true if the choice changed
	bool SystemComboImGui(const char* label, int& epsg);
	//InputText on a std::string, growing it as the text grows (as imgui_stdlib does)
	bool InputString(const char* label, std::string& text);
}