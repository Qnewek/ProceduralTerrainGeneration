#include "TerrainGenApp.h"
#include <iostream>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "implot.h"
#include "glm/glm.hpp"
#include "glm/gtc/matrix_transform.hpp"
#include "stb_image.h"

#include "MapImportSys.h"
#include "NoiseBasedGenerationSys.h"
#include "RenderPanels.h"
#include "TerrainGenerationSys.h"
#include "TerrainMaterials.h"
#include "VegetationModels.h"

#ifndef NDEBUG
namespace {
	const char* GlDebugTypeName(GLenum type)
	{
		switch (type) {
		case GL_DEBUG_TYPE_ERROR: return "ERROR";
		case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: return "DEPRECATED";
		case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR: return "UB";
		case GL_DEBUG_TYPE_PORTABILITY: return "PORTABILITY";
		case GL_DEBUG_TYPE_PERFORMANCE: return "PERF";
		default: return "OTHER";
		}
	}

	const char* GlDebugSeverityName(GLenum severity)
	{
		switch (severity) {
		case GL_DEBUG_SEVERITY_HIGH: return "HIGH";
		case GL_DEBUG_SEVERITY_MEDIUM: return "MEDIUM";
		case GL_DEBUG_SEVERITY_LOW: return "LOW";
		default: return "INFO";
		}
	}

	void APIENTRY GlDebugCallback(GLenum, GLenum type, GLuint id, GLenum severity, GLsizei, const GLchar* message, const void*)
	{
		if (severity == GL_DEBUG_SEVERITY_NOTIFICATION) {
			return;
		}
		std::cerr << "[OpenGL " << GlDebugTypeName(type) << " " << GlDebugSeverityName(severity) << " #" << id << "]: " << message << std::endl;
	}
}
#endif

TerrainGenApp::TerrainGenApp() : deltaTime(0.0f), lastFrame(0.0), windowWidth(0), windowHeight(0),
rightPanelWidth(400.0f), topPanelHeight(30.0f), bottomPanelHeight(280.0f), leftPanelWidth(400.0f), window(nullptr), renderer(),
camera(1920, 1080, glm::vec3(0.0f, 256.0f, 0.0f), 100.0f, 5000.0f)
{
}

TerrainGenApp::~TerrainGenApp()
{
	Shutdown();
}

void TerrainGenApp::Shutdown()
{
	if (!glfwInitialized && !window && !imguiInitialized) {
		return;
	}
	if (window) {
		glfwHideWindow(window);
	}
	//Destroy all GL-owning objects before tearing down the OpenGL context; the modes first, they point at the shared services
	editorCamera.Release();
	activeMode = nullptr;
	mapImport = nullptr;
	for (int i = static_cast<int>(modes.size()) - 1; i >= 0; i--) {
		modes[i].reset();
		modeReady[i] = false;
	}
	services.Release();
	clouds.reset();
	sky.reset();
	metrics.reset();

	if (imguiInitialized) {
		ImGui_ImplOpenGL3_Shutdown();
		ImGui_ImplGlfw_Shutdown();
		ImPlot::DestroyContext();
		ImGui::DestroyContext();
		imguiInitialized = false;
	}
	if (window) {
		glfwDestroyWindow(window);
		window = nullptr;
	}
	if (glfwInitialized) {
		glfwTerminate();
		glfwInitialized = false;
	}
}


bool TerrainGenApp::Initialize()
{
	//Window & OpenGL initialization
    if (!glfwInit()) {
        std::cout << "[ERROR] Failed to initialize GLFW" << std::endl;
        return false;
    }
    glfwInitialized = true;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_MAXIMIZED, GLFW_TRUE);
#ifndef NDEBUG
	glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif
    
    int initWidth = 1920, initHeight = 1080;
    if (GLFWmonitor* primaryMonitor = glfwGetPrimaryMonitor()) {
        if (const GLFWvidmode* mode = glfwGetVideoMode(primaryMonitor)) {
            initWidth = mode->width;
            initHeight = mode->height;
        }
    }

    window = glfwCreateWindow(initWidth, initHeight, "Procedural terrain generator", NULL, NULL);

    if (!window)
    {
        std::cout << "[ERROR] Failed to create GLFW window" << std::endl;
        Shutdown();
        return false;
    }

    GLFWimage images[1];
    images[0].pixels = stbi_load("res/image/icon.png", &images[0].width, &images[0].height, nullptr, 4);
    if (images[0].pixels) {
        glfwSetWindowIcon(window, 1, images);
        stbi_image_free(images[0].pixels);
    }

    UpdateWindowSize();

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    if (glewInit() != GLEW_OK) {
        std::cout << "[ERROR] Failed to initialize GLEW" << std::endl;
        Shutdown();
        return false;
    }

#ifndef NDEBUG
    GLint contextFlags = 0;
    glGetIntegerv(GL_CONTEXT_FLAGS, &contextFlags);
    if (contextFlags & GL_CONTEXT_FLAG_DEBUG_BIT) {
        glEnable(GL_DEBUG_OUTPUT);
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
        glDebugMessageCallback(GlDebugCallback, nullptr);
        glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DEBUG_SEVERITY_NOTIFICATION, 0, nullptr, GL_FALSE);
    }
#endif

    glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
 //   glEnable(GL_CULL_FACE);
	//glCullFace(GL_CW);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
	ImPlot::CreateContext();
    
	ImGui_ImplGlfw_InitForOpenGL(window, true);
	ImGui_ImplOpenGL3_Init("#version 450");
	imguiInitialized = true;

    metrics = std::make_unique<FrameMetrics>();
    services.Initialize();

    //Logic initialization
	renderer.SetPatches(4);
	camera.SetScreenSize(ViewportWidth(), ViewportHeight());
	modes[0] = std::make_unique<NoiseBasedGenerationSys>();
	modes[1] = std::make_unique<TerrainGenerationSys>();
	auto mapImportMode = std::make_unique<MapImportSys>();
	mapImport = mapImportMode.get();
	modes[mapImportIndex] = std::move(mapImportMode);
	//Imported map works in every mode (maps sent to it, the question about unsaved changes), the start mode is Noise heightmap
	if (!EnsureReady(mapImportIndex) || !Activate(0)) {
		Shutdown();
		return false;
	}
	sky = std::make_unique<Sky>();
	clouds = std::make_unique<Clouds>();
    if (!sky->Initialize() || !clouds->Initialize()) {
        Shutdown();
        return false;
    }

    std::cout << "[LOG] Hub initialized" << std::endl;
    return true;
}

void TerrainGenApp::Start()
{
    lastFrame = glfwGetTime();
    while (!glfwWindowShouldClose(window))
    {
        glfwPollEvents();
        //Closing the window with an unsaved project asks first; restore if closed while minimized so the modal is visible
        if (glfwWindowShouldClose(window) && mapImport->HasUnsavedChanges()) {
            glfwSetWindowShouldClose(window, GLFW_FALSE);
            mapImport->RequestQuit();
            if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) != 0) {
                glfwRestoreWindow(window);
            }
        }
        if (mapImport->TakeQuit()) {
            glfwSetWindowShouldClose(window, GLFW_TRUE);
            continue;
        }
        if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) != 0) {
            ImGui_ImplGlfw_Sleep(10);
            lastFrame = glfwGetTime();
            continue;
        }

        const double currentFrame = glfwGetTime();
        const double frameSeconds = std::max(0.0, currentFrame - lastFrame);
        deltaTime = std::clamp(static_cast<float>(frameSeconds), 0.0f, 0.1f);
        lastFrame = currentFrame;

        UpdateWindowSize();
        camera.SetScreenSize(ViewportWidth(), ViewportHeight());

        editorCamera.Update(window, camera, ViewportRect(), activeMode->FlatViewZoom());
        //Keys typed into an ImGui text field must not steer the camera
        camera.SteerCamera(window, deltaTime, true, ImGui::GetIO().WantTextInput);

        bool reloadKeyDown = glfwGetKey(window, GLFW_KEY_F5) == GLFW_PRESS;
        if (reloadKeyDown && !reloadKeyWasDown) {
            ReloadShaders();
        }
        reloadKeyWasDown = reloadKeyDown;
        services.Update();
        assetImport.Update(*services.Vegetation(), *services.Materials());
        services.Vegetation()->Update();

        //The active mode installs finished background generation and starts the pending one; the others only finish what has to
        //finish (a project save started before leaving the mode or before closing the window)
        RenderContext context = Context();
        for (size_t i = 0; i < modes.size(); i++) {
            if (modes[i].get() == activeMode) {
                activeMode->Update(context);
            }
            else if (modeReady[i]) {
                modes[i]->BackgroundUpdate(context);
            }
        }
        //The sky and the light colors of this frame, read by every lit shader (also in the 2D map)
        light.Update(deltaTime);
        sky->Update(camera, light);

		Draw();
        //The depth of the scene is still there: the point a drag started this frame turns around
        editorCamera.AfterDraw(camera, ViewportRect());
        ImGuiRender();
        //"Send map" pressed in a Saving tab this frame: the map opens in the Imported map mode once it is installed (with unsaved
        //changes after the question, drawn in every mode; Cancel leaves the user where they were)
        if (std::optional<mapproject::Project> sent = activeMode->TakeSentMap()) {
            mapImport->Receive(std::move(*sent));
        }
        if (mapImport->TakeReceived()) {
            Activate(mapImportIndex);
        }
        metrics->EndFrame(frameSeconds * 1000.0, (glfwGetTime() - currentFrame) * 1000.0, camera.GetPosition(), activeMode->HoleInView());

        glfwSwapBuffers(window);
    }

    Shutdown();
}


void TerrainGenApp::UpdateWindowSize()
{
    int framebufferWidth = 0, framebufferHeight = 0;
    glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
    if (framebufferWidth > 0 && framebufferHeight > 0) {
        windowWidth = framebufferWidth;
        windowHeight = framebufferHeight;
    }
}

void TerrainGenApp::Draw()
{
    glEnable(GL_SCISSOR_TEST);
    glViewport(static_cast<int>(leftPanelWidth), static_cast<int>(bottomPanelHeight), ViewportWidth(), ViewportHeight());
    glScissor(static_cast<int>(leftPanelWidth), static_cast<int>(bottomPanelHeight), ViewportWidth(), ViewportHeight());
    renderer.Clear(glm::vec3(0.0f, 0.0f, 0.0f));

    metrics->BeginScene();
    services.Materials()->Bind();
    const bool flat = activeMode->FlatView();
    if (!flat) {
        sky->Draw(camera, light, clouds->RenderSky(camera, light));
    }
    RenderContext context = Context();
    activeMode->Draw(context);
    if (!flat) {
        clouds->DrawOver(camera, light);
    }
    metrics->EndScene();

    glDisable(GL_SCISSOR_TEST);
}

void TerrainGenApp::ReloadShaders()
{
    for (size_t i = 0; i < modes.size(); i++) {
        if (modeReady[i]) {
            modes[i]->ReloadShaders();
        }
    }
    services.ReloadShaders();
    sky->ReloadShader();
    clouds->ReloadShader();
}

bool TerrainGenApp::EnsureReady(int mode)
{
    if (modeReady[mode]) {
        return true;
    }
    if (!modes[mode]->Initialize(services)) {
        std::cout << "[ERROR] Failed to initialize the mode " << modes[mode]->Name() << std::endl;
        return false;
    }
    modeReady[mode] = true;
    return true;
}

bool TerrainGenApp::Activate(int mode)
{
    ITerrainMode* next = modes[mode].get();
    if (next == activeMode) {
        return true;
    }
    if (!EnsureReady(mode)) {
        return false;
    }
    if (activeMode) {
        activeMode->OnDeactivate();
    }
    activeMode = next;
    activeMode->OnActivate(camera);
    return true;
}

void TerrainGenApp::ImGuiRender()
{
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    editorCamera.ImGuiWheel(window, camera, ViewportRect(), activeMode->FlatViewZoom());

    //Left panel
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(leftPanelWidth, static_cast<float>(windowHeight)), ImGuiCond_Always);
    //Side panels hold tabs; the content of a tab scrolls on its own, so the panel itself does not
    ImGui::Begin("View", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    leftPanelWidth = ImGui::GetWindowWidth() <= windowWidth / 2 ? ImGui::GetWindowWidth() : windowWidth / 2;
    //Shared tabs first, so they keep their place when the mode changes
    std::vector<PanelTabs::Tab> viewTabs = {
        { "Display", [this] { activeMode->ImGuiDisplay(); } },
        { "Camera", [this] { RenderPanels::CameraSettings(camera); editorCamera.ImGuiDraw(); } },
        { "Sun & sky", [this] { RenderPanels::LightSettings(light); } },
        { "Materials", [this] { RenderPanels::MaterialSettings(*services.Materials()); assetImport.MaterialsImGui(*services.Materials()); } },
        { "Vegetation", [this] {
            activeMode->ImGuiVegetation();
            RenderPanels::VegetationModelList(*services.Vegetation(), light);
            assetImport.ModelsImGui(*services.Vegetation());
        } },
    };
    if (activeMode->HasPresets()) {
        viewTabs.push_back({ "Presets", [this] { activeMode->ImGuiPresets(camera); } });
    }
    viewTabs.push_back({ "Saving", [this] { activeMode->ImGuiSaving(); } });
    viewTabs.push_back({ "About", [] {
        ImGui::TextWrapped("Hi Dear User!\n"
            "I am more than happy to be able to introduce my Procedural Generation App to you.\n"
            "It a project ive been working on for some time now because the field it covers extremely interests me and it was the topic of my thesis.\n"
            "I hope you will find it a bit interesting and fun to play with "
            "and feel free to contact me if you have any questions or suggestions.\n");
    } });
    viewPanelTabs.Draw("view", viewTabs);
    ImGui::End();

	//Right panel
    ImGui::SetNextWindowPos(ImVec2(windowWidth - rightPanelWidth, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rightPanelWidth, static_cast<float>(windowHeight)), ImGuiCond_Always);
    ImGui::Begin("Generation", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    rightPanelWidth = ImGui::GetWindowWidth() <= windowWidth/2 ? ImGui::GetWindowWidth() : windowWidth/2;

    activeMode->ImGuiRightPanel();
    ImGui::End();

	//Top panel
    ImGui::SetNextWindowPos(ImVec2(leftPanelWidth, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(windowWidth - rightPanelWidth - leftPanelWidth, topPanelHeight), ImGuiCond_Always);
	ImGui::Begin("Mode", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoTitleBar);
	ImGui::Text("Mode: ");
    ImGui::SameLine();
    for (size_t i = 0; i < modes.size(); i++) {
        if (ImGui::Button(modes[i]->Name())) {
            Activate(static_cast<int>(i));
        }
        ImGui::SameLine();
    }
    if (ImGui::Button("Reload shaders (F5)"))
    {
        ReloadShaders();
    }
    ImGui::End();

	//Bottom panel
    ImGui::SetNextWindowPos(ImVec2(leftPanelWidth, windowHeight - bottomPanelHeight), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(windowWidth - rightPanelWidth - leftPanelWidth, bottomPanelHeight), ImGuiCond_Always);
    ImGui::Begin("OutPut", nullptr, ImGuiWindowFlags_None | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    if (ImGui::Checkbox("VSync (turn off to measure frame time)", &vsync)) {
        glfwSwapInterval(vsync ? 1 : 0);
    }
    metrics->ImGuiOutput();

    RenderPanels::CameraOutput(camera);
    activeMode->ImGuiOutput(camera);
    bottomPanelHeight = ImGui::GetWindowHeight() <= windowHeight / 3 ? ImGui::GetWindowHeight() : windowHeight / 3;

    ImGui::End();

    //Names of the maps shown side by side, over the scene drawn this frame
    activeMode->ImGuiMapLabels();
    //In every mode: closing the window asks about an unsaved project too
    mapImport->ImGuiModals();

    ImGui::Render();
    metrics->BeginUi();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    metrics->EndUi();
}