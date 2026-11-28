#include "TerrainGenApp.h"
#include "GpuHeightCheck.h"
#include "VegetationCheck.h"

#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

namespace {
	void PrintUsage(const char* program)
	{
		std::cout << "Usage: " << (program ? program : "ProceduralTerrainGenerator") << " [options]\n"
			<< "  --help, -h                         Show this help message and exit\n"
			<< "  --gpu-check [--no-timings]         Run compute shader and erosion verification\n"
			<< "  --vegetation-preview [folder]      Save model LOD and impostor contact sheets\n"
			<< "  --vegetation-bench [density] [eye] [screenshot] [view] [sun]\n"
			<< "                                     Benchmark infinite forest rendering\n";
	}
}

int main(int argc, char* argv[])
{
	try {
		enum class Mode { APP, GPU_CHECK, VEGETATION_PREVIEW, VEGETATION_BENCH };
		Mode mode = Mode::APP;
		bool timings = true;
		std::string previewFolder = "vegetation_preview";
		float benchDensity = 1.0f;
		float benchEye = 30.0f;
		std::string benchScreenshot;
		float benchView = 0.0f;
		float benchSun = 0.0f;

		if (argc > 1) {
			if (std::strcmp(argv[1], "--help") == 0 || std::strcmp(argv[1], "-h") == 0) {
				PrintUsage(argv[0]);
				return 0;
			}
			if (std::strcmp(argv[1], "--gpu-check") == 0) {
				mode = Mode::GPU_CHECK;
				timings = !(argc > 2 && std::strcmp(argv[2], "--no-timings") == 0);
			}
			else if (std::strcmp(argv[1], "--vegetation-preview") == 0) {
				mode = Mode::VEGETATION_PREVIEW;
				if (argc > 2) {
					previewFolder = std::filesystem::absolute(argv[2]).string();
				}
			}
			else if (std::strcmp(argv[1], "--vegetation-bench") == 0) {
				mode = Mode::VEGETATION_BENCH;
				benchDensity = argc > 2 ? static_cast<float>(std::atof(argv[2])) : 1.0f;
				benchEye = argc > 3 ? static_cast<float>(std::atof(argv[3])) : 30.0f;
				if (argc > 4 && argv[4][0] != '\0') {
					benchScreenshot = std::strcmp(argv[4], "-") == 0 ? "-" : std::filesystem::absolute(argv[4]).string();
				}
				benchView = argc > 5 ? static_cast<float>(std::atof(argv[5])) : 0.0f;
				benchSun = argc > 6 ? static_cast<float>(std::atof(argv[6])) : 0.0f;
			}
			else {
				std::cerr << "[ERROR] Unknown option: " << argv[1] << "\n";
				PrintUsage(argv[0]);
				return 1;
			}
		}

		//Shaders and textures are loaded from res/ relative to the working directory
		std::error_code error;
		if (!std::filesystem::exists("res", error)) {
			std::filesystem::current_path(PTG_RESOURCE_DIR, error);
			if (error) {
				std::cout << "[ERROR] Cannot find res/ - run from the ProceduralTerrainGenerator directory" << std::endl;
				return -1;
			}
		}

		if (mode == Mode::GPU_CHECK) {
			return RunGpuHeightCheck(timings);
		}
		if (mode == Mode::VEGETATION_PREVIEW) {
			if (argc <= 2) {
				previewFolder = "vegetation_preview";
			}
			return RunVegetationPreview(previewFolder);
		}
		if (mode == Mode::VEGETATION_BENCH) {
			return RunVegetationBench(benchDensity, benchEye, benchScreenshot, benchView, benchSun);
		}

		auto app = std::make_unique<TerrainGenApp>();
		if (!app->Initialize()) {
			std::cout << "[ERROR] Application initialization failed" << std::endl;
			return -1;
		}
		app->Start();
		return 0;
	}
	catch (const std::exception& e) {
		std::cerr << "[FATAL] Unhandled exception: " << e.what() << std::endl;
		return -1;
	}
	catch (...) {
		std::cerr << "[FATAL] Unhandled unknown exception" << std::endl;
		return -1;
	}
}
