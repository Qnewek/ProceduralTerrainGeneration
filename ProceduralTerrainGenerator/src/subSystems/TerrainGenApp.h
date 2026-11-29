#pragma once

#include <GL/glew.h>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <memory>

#include "AppServices.h"
#include "AssetImportPanel.h"
#include "FrameMetrics.h"
#include "Renderer.h"
#include "Camera.h"
#include "EditorCamera.h"
#include "ITerrainMode.h"
#include "LightSource.h"
#include "Clouds.h"
#include "Sky.h"
#include "PanelTabs.h"

class MapImportSys;

class TerrainGenApp
{
public:
	TerrainGenApp();
	~TerrainGenApp();

	bool Initialize();
	void Start();

private:
	void Draw();
	void ImGuiRender();
	//Releases GL resources, ImGui and GLFW in context-safe order
	void Shutdown();
	//Rebuilds all shaders from their source files (F5)
	void ReloadShaders();
	//Reads the current drawable area of the window; keeps the last size while minimized
	void UpdateWindowSize();

	//Initializes the mode if it was not yet; false if that fails
	bool EnsureReady(int mode);
	//Makes mode the active one: initializes it on its first activation (false if that fails, the old mode stays), then
	//OnDeactivate of the old one and OnActivate of the new one
	bool Activate(int mode);
	//Index of the Imported map mode in modes
	static constexpr int mapImportIndex = 2;

private:
	//Generator, erosion, water, materials and vegetation models shared by the modes; released in Shutdown after the modes
	AppServices services;
	//The modes in the order of their buttons (Noise heightmap, TerrainGen, Imported map); owned via unique_ptr so they are destroyed
	//before the GL context in Shutdown. A mode is initialized on its first activation, Imported map at once (it receives maps
	//and asks about unsaved changes in every mode)
	std::array<std::unique_ptr<ITerrainMode>, 3> modes;
	std::array<bool, 3> modeReady{};
	ITerrainMode* activeMode = nullptr;
	//The Imported map mode with its own API (receiving maps, the quit question); also in modes
	MapImportSys* mapImport = nullptr;
	//The context passed to the modes this frame
	RenderContext Context() { return RenderContext{ renderer, camera, light, deltaTime }; }

	//Time variables
	float deltaTime;
	double lastFrame;

	//Performance panel data; holds OpenGL objects, so it is released before the context
	std::unique_ptr<FrameMetrics> metrics;
	bool vsync = true;
	//Tabs of the left panel (view, camera, sun, files); the right panel's tabs belong to the mode's subsystem
	PanelTabs viewPanelTabs;

	//F5 state in the previous frame, so a held key reloads shaders once
	bool reloadKeyWasDown = false;

	//Window Layout variables
	int windowWidth, windowHeight;
	float rightPanelWidth, topPanelHeight, bottomPanelHeight, leftPanelWidth;

	//Size of the 3D viewport between the ImGui panels, in pixels
	int ViewportWidth() const { return std::max(1, static_cast<int>(windowWidth - rightPanelWidth - leftPanelWidth)); }
	int ViewportHeight() const { return std::max(1, static_cast<int>(windowHeight - topPanelHeight - bottomPanelHeight)); }
	//x, y, width, height of the 3D view in framebuffer pixels, origin at the bottom left (as glViewport in Draw)
	glm::ivec4 ViewportRect() const { return { static_cast<int>(leftPanelWidth), static_cast<int>(bottomPanelHeight), ViewportWidth(), ViewportHeight() }; }
	GLFWwindow* window;
	bool glfwInitialized = false;
	bool imguiInitialized = false;
	Renderer renderer;
	Camera camera;
	EditorCamera editorCamera;
	//"Add models" / "Add materials" sections of the Vegetation and Materials tabs
	AssetImportPanel assetImport;
	//The sun
	LightSource light;
	std::unique_ptr<Sky> sky;
	std::unique_ptr<Clouds> clouds;
};