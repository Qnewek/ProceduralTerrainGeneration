#pragma once

namespace utilities
{
	//Fills vertices with a resolution x resolution grid of quad patches (4 vertices each) centred at the origin
	//@param width, height - size of the whole grid in world units
	//@param stride - number of floats per vertex
	//@param posOffset, texOffset - offsets of the position (3 floats) and texture coordinates (2 floats) in a vertex
	void GenerateVerticesForResolution(float* vertices, const int& width, const int& height, int resolution, const unsigned int& stride, unsigned int posOffset, unsigned int texOffset);
}
