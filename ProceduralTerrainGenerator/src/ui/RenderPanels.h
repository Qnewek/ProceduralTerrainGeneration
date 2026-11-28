#pragma once

class Camera;
class ChunkWorld;
class GrassLayer;
class LightSource;
class NoisePreview;
class ShadowMap;
class TerrainMaterials;
class VegetationLayer;
class VegetationModels;
class WaterSurface;

//ImGui sections of the render and scene classes (src/opengl, src/scene stay free of ImGui). Each class names RenderPanels a friend,
//so a section edits the settings it shows in place, as the former ImGuiDraw methods of the classes did
struct RenderPanels {
	//"Detail distance" of the chunk quadtree (Display tab, infinite generation)
	static void ChunkWorldSettings(ChunkWorld& chunks);
	//Time from the last parameter change until the view was current and in full detail (Output panel); nothing before the first change
	static void ChunkWorldUpdateTimes(const ChunkWorld& chunks);
	static void GrassSettings(GrassLayer& grass);
	//The previewed noise as a grey image as wide as the panel; nothing before the first preview
	static void NoisePreviewImage(const NoisePreview& preview);
	static void ShadowSettings(ShadowMap& shadows);
	static void WaterSettings(WaterSurface& water);
	//Placement settings of the plants with VegetationViewSettings under them
	static void VegetationSettings(VegetationLayer& vegetation);
	//Levels of detail, impostors and distances of the plants, and what was drawn
	static void VegetationViewSettings(VegetationLayer& vegetation);
	//"Materials" tab: the material list and the settings of the TEXTURED mode
	static void MaterialSettings(TerrainMaterials& materials);
	//"Vegetation" tab: list of models and their levels of detail, preview of the selected model (rendered while it is visible)
	static void VegetationModelList(VegetationModels& models, const LightSource& light);
	static void CameraSettings(Camera& camera);
	//Key help and the camera position (Output panel)
	static void CameraOutput(const Camera& camera);
	//"Sun & sky" tab: sun, moon, fog and clouds
	static void LightSettings(LightSource& light);
};
