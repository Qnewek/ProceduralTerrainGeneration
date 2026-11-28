#pragma once

//Display modes of the terrain (no ImGui: the render code reads them, ui/utilities.h has their combo)
namespace utilities
{
	//Values match displayMode in Terrain_evalTes.shader (TEXTURED: MODE_TEXTURED in Terrain_fragment.shader)
	enum class heightMapMode
	{
		GREYSCALE,
		TOPOGRAPHICAL,
		MONOCOLOR,
		BIOMES,
		SLOPE,
		CURVATURE,
		TEXTURED,
		LAND_COVER		//classes of the land cover (Imported map with land cover, TerrainView::SetLandCover)
	};
}
