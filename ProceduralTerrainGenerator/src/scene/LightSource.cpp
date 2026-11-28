#include "LightSource.h"

#include <algorithm>
#include <cmath>

namespace {
	//World units per metre (vegetation::unitsPerMetre in TerrainGen); the haze is set in metres
	constexpr float unitsPerMetre = 4.0f;
	//Extinction that leaves 2% of the light over the visibility distance: -ln(0.02)
	constexpr float visibilityContrast = 3.912f;
	//The night passes this many times faster in the day cycle
	constexpr float nightSpeedUp = 3.0f;
	//Tilt of the moon's path about the azimuth axis (degrees)
	constexpr float moonTilt = 25.0f;
	//Sun heights (sin of the elevation): the directional light becomes the moon below the first (the sunlight ends at -0.01, sky.glsl),
	//the moonlight is full below the second
	const float moonSwitch = std::sin(glm::radians(-4.0f));
	const float moonFull = std::sin(glm::radians(-12.0f));
}

glm::vec3 LightSource::GetMoonDirection() const
{
	//Rotation of the point opposite the sun about the horizontal azimuth axis: it rises and sets with the sun, but passes the
	//midnight sky moonTilt degrees off the zenith
	const float a = glm::radians(azimuth), t = glm::radians(moonTilt);
	const glm::vec3 axis(std::cos(a), 0.0f, std::sin(a));
	const glm::vec3 p = -GetDirection();
	return p * std::cos(t) + glm::cross(axis, p) * std::sin(t) + axis * glm::dot(axis, p) * (1.0f - std::cos(t));
}

float LightSource::GetMoonLight() const
{
	if (!moon) {
		return 0.0f;
	}
	const float t = std::clamp((moonSwitch - GetDirection().y) / (moonSwitch - moonFull), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t) * moonBrightness;
}

glm::vec3 LightSource::GetLightDirection() const
{
	return moon && GetDirection().y < moonSwitch ? GetMoonDirection() : GetDirection();
}

glm::vec3 LightSource::GetDirection() const
{
	const float a = glm::radians(azimuth), e = glm::radians(elevation);
	return glm::vec3(std::cos(e) * std::cos(a), std::sin(e), std::cos(e) * std::sin(a));
}

void LightSource::SetElevation(float degrees)
{
	elevation = std::fmod(degrees + 90.0f, 360.0f);
	elevation = (elevation < 0.0f ? elevation + 360.0f : elevation) - 90.0f;
}

void LightSource::Update(float seconds)
{
	const float wind = glm::radians(windAzimuth);
	//Wrapped well inside the float precision; the cloud noise repeats long before (Clouds: the weather map tile)
	windOffset = glm::mod(windOffset + glm::vec2(std::cos(wind), std::sin(wind)) * windSpeed * seconds, glm::vec2(240000.0f));
	if (!dayCycle || dayMinutes <= 0.0f) {
		return;
	}
	float degrees = seconds * 360.0f / (dayMinutes * 60.0f);
	if (GetDirection().y < -0.1f) {
		degrees *= nightSpeedUp;
	}
	SetElevation(elevation + degrees);
}

float LightSource::GetHazeDensity() const
{
	return hazeVisibility > 0.0f ? visibilityContrast / (hazeVisibility * 1000.0f * unitsPerMetre) : 0.0f;
}

glm::vec4 LightSource::GetCloudLayer() const
{
	if (!clouds) {
		return glm::vec4(0.0f);
	}
	return glm::vec4(cloudBase, cloudBase + cloudThickness, cloudCoverage, cloudShadows);
}

glm::vec4 LightSource::GetCloudWind() const
{
	return glm::vec4(windOffset, unitsPerMetre, cloudDensity);
}

float LightSource::GetHazeFalloff() const
{
	return 1.0f / (std::max(hazeHeight, 1.0f) * unitsPerMetre);
}
