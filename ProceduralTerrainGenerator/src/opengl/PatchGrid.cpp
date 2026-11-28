#include "PatchGrid.h"

namespace utilities
{
	void GenerateVerticesForResolution(float* vertices, const int& width, const int& height, int resolution, const unsigned int& stride, unsigned int posOffset, unsigned int texOffset){
		for (int i = 0; i < resolution; i++)
		{
			for (int j = 0; j < resolution; j++)
			{
				//Bottom left
				vertices[(i * resolution + j) * 4 * stride + (stride * 0) + posOffset + 0] = -width / 2.0f + (i) * (float)width / (float)(resolution);
				vertices[(i * resolution + j) * 4 * stride + (stride * 0) + posOffset + 1] = 0.0f;
				vertices[(i * resolution + j) * 4 * stride + (stride * 0) + posOffset + 2] = -height / 2.0f + (j) * (float)height / (float)(resolution);
				vertices[(i * resolution + j) * 4 * stride + (stride * 0) + texOffset + 0] = (float)(i) / (float)(resolution);
				vertices[(i * resolution + j) * 4 * stride + (stride * 0) + texOffset + 1] = (float)(j) / (float)(resolution);
				//Bottom right
				vertices[(i * resolution + j) * 4 * stride + (stride * 1) + posOffset + 0] = -width / 2.0f + (i + 1) * (float)width / (float)(resolution);
				vertices[(i * resolution + j) * 4 * stride + (stride * 1) + posOffset + 1] = 0.0f;
				vertices[(i * resolution + j) * 4 * stride + (stride * 1) + posOffset + 2] = -height / 2.0f + (j) * (float)height / (float)(resolution);
				vertices[(i * resolution + j) * 4 * stride + (stride * 1) + texOffset + 0] = (float)(i + 1) / (float)(resolution);
				vertices[(i * resolution + j) * 4 * stride + (stride * 1) + texOffset + 1] = (float)(j) / (float)(resolution);
				//Top left
				vertices[(i * resolution + j) * 4 * stride + (stride * 2) + posOffset + 0] = -width / 2.0f + (i) * (float)width / (float)(resolution);
				vertices[(i * resolution + j) * 4 * stride + (stride * 2) + posOffset + 1] = 0.0f;
				vertices[(i * resolution + j) * 4 * stride + (stride * 2) + posOffset + 2] = -height / 2.0f + (j+1) * (float)height / (float)(resolution);
				vertices[(i * resolution + j) * 4 * stride + (stride * 2) + texOffset + 0] = (float)(i) / (float)(resolution);
				vertices[(i * resolution + j) * 4 * stride + (stride * 2) + texOffset + 1] = (float)(j + 1) / (float)(resolution);
				//Top right
				vertices[(i * resolution + j) * 4 * stride + (stride * 3) + posOffset + 0] = -width / 2.0f + (i + 1) * (float)width / (float)(resolution);
				vertices[(i * resolution + j) * 4 * stride + (stride * 3) + posOffset + 1] = 0.0f;
				vertices[(i * resolution + j) * 4 * stride + (stride * 3) + posOffset + 2] = -height / 2.0f + (j + 1) * (float)height / (float)(resolution);
				vertices[(i * resolution + j) * 4 * stride + (stride * 3) + texOffset + 0] = (float)(i + 1) / (float)(resolution);
				vertices[(i * resolution + j) * 4 * stride + (stride * 3) + texOffset + 1] = (float)(j + 1) / (float)(resolution);
			}
		}
	}
}
