#pragma once

#include "glm/glm.hpp"

#include "RiverConfig.h"

//Settings of the river network of the REGION method (hydrology::Compute), shared by the Rivers tab of TerrainGen and the Edit tab
//of Imported map: the sampling grid, the rivers and lakes, and the statistics of the network
namespace riverpanel {
	//How the mode shows the settings
	struct Units {
		const char* lengthShort = "texels";		//after the numbers of lengths
		const char* lengthName = "texels";		//in sentences
		//Shown height = height of the network * heightToShown (TerrainGen: heights of the terrain, Imported map: metres)
		float heightToShown = 1.0f;
		const char* heightFormat = "%.4f";
		float surfaceDropMax = 0.02f, lakeDepthMax = 0.05f;		//shown units
		float sourceAreaMin = 1.0e4f;
		//The settings change the network when a slider is released (a network is computed per change), not while it moves
		bool applyOnRelease = false;
		//The rivers are carved into the terrain (the tooltips say what that changes)
		bool carved = true;
	};

	//Map units between samples of the terrain the water flows over; keeps regionSize valid for the new cell size (Preset.cpp)
	//@return true if it changed
	bool CellSize(rivers::RiverConfig& config, const Units& units);
	//Source area, widths, bends, smoothing, surface drop, lakes
	//@return true if a setting changed (with applyOnRelease: a slider was released after a change)
	bool NetworkSettings(rivers::RiverConfig& config, const Units& units);
	//Statistics of a computed network
	//@param cells - size of its sampling grid
	void NetworkStats(int riverCells, int lakes, int lakeCells, double ms, glm::ivec2 cells);
}
