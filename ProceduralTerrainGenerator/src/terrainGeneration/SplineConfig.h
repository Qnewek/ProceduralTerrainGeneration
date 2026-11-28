#pragma once

#include <vector>

//Splines of the terrain: plain data, edited by the UI and read by the generators (part of WorldConfig.h)

//Component noises of the terrain
enum class WorldGenParameter {
	CONTINENTALNESS,
	MOUNTAINOUSNESS,
	WEIRDNESS
};

//How the component noises are combined into elevation
enum class EvaluationMethod {
	LINEAR_COMBINE,
	SPLINE_COMBINE,
	//Base land shape from continentalness with mountains on top: amplitude from mountainousness, shape from weirdness
	//read as peaks and valleys (see TerrainConfig::seaLevel)
	LAYERED,
	//Height = a curve over continentalness whose points are numbers or curves over mountainousness, whose points are numbers
	//or curves over weirdness (TerrainConfig::nested, NestedSpline.h)
	NESTED
};

//Control points of a spline mapping a noise value [-1, 1] to a factor [0, 1]
struct SplinePoints {
	std::vector<double> x{}, y{};
	bool cubic = false;		//cubic spline if true, linear interpolation otherwise
};

struct NestedCurve;
//A point of a nested curve: the value y, or (sub holds one curve) the value of a curve over the next noise
struct NestedPoint {
	double x = 0.0, y = 0.0;
	std::vector<NestedCurve> sub{};	//empty = the constant y, otherwise exactly 1 curve one level down
};
//A curve of the NESTED method: over continentalness (root), mountainousness (its children) or weirdness (theirs, numbers only).
//Points with strictly ascending x from -1 to 1, values in [0, 1]; rules and limits in NestedSpline.h
struct NestedCurve {
	std::vector<NestedPoint> points{};
	bool cubic = false;		//monotone cubic (PCHIP, as SampleSpline) if true, straight segments otherwise
};
struct NestedTerrain {
	NestedCurve root{};		//over continentalness; empty = not made yet (filled from the LAYERED curves on use)
	float seaLevel = 0.06f;	//height of the water surface, in [0, 1]
};
