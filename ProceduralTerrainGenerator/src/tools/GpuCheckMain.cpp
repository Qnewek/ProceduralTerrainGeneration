#include "GpuHeightCheck.h"
#include "ResourceDir.h"

#include <cstring>
#include <exception>
#include <iostream>

//ptg_gpu_check [--no-timings]: verification of the compute shader generation (GpuHeightCheck.h); exit code 0 = all checks passed
int main(int argc, char* argv[])
{
	try {
		bool timings = true;
		for (int i = 1; i < argc; i++) {
			if (std::strcmp(argv[i], "--no-timings") == 0) {
				timings = false;
			}
			else {
				const bool help = std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0;
				if (!help) {
					std::cerr << "[ERROR] Unknown option: " << argv[i] << "\n";
				}
				std::cout << "Usage: ptg_gpu_check [--no-timings]\n"
					<< "  --no-timings    Skip the GPU time measurements (meaningless on a software renderer)\n";
				return help ? 0 : 1;
			}
		}
		if (!platform::EnterResourceDir(argv[0])) {
			return -1;
		}
		return RunGpuHeightCheck(timings);
	}
	catch (const std::exception& e) {
		std::cerr << "[FATAL] Unhandled exception: " << e.what() << std::endl;
		return -1;
	}
}
