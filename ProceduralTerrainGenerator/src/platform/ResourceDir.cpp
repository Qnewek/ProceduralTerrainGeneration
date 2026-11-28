#include "ResourceDir.h"

#include <iostream>
#include <system_error>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace platform {
	std::filesystem::path ExecutableDir(const char* argv0)
	{
		std::error_code error;
#ifdef _WIN32
		std::vector<wchar_t> buffer(MAX_PATH);
		for (;;) {
			const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
			if (length == 0) {
				break;
			}
			if (length < buffer.size()) {
				return std::filesystem::path(std::wstring(buffer.data(), length)).parent_path();
			}
			buffer.resize(buffer.size() * 2);
		}
#else
		const std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", error);
		if (!error && !self.empty()) {
			return self.parent_path();
		}
#endif
		if (argv0 == nullptr || argv0[0] == '\0') {
			return {};
		}
		const std::filesystem::path absolute = std::filesystem::absolute(argv0, error);
		return error ? std::filesystem::path() : absolute.parent_path();
	}

	std::optional<std::filesystem::path> FindResourceDir(const std::filesystem::path& exeDir, const std::filesystem::path& workingDir,
		const std::filesystem::path& fallback)
	{
		for (const std::filesystem::path* dir : { &exeDir, &workingDir, &fallback }) {
			std::error_code error;
			if (!dir->empty() && std::filesystem::is_directory(*dir / "res", error)) {
				return *dir;
			}
		}
		return std::nullopt;
	}

	bool EnterResourceDir(const char* argv0)
	{
		std::error_code error;
		const std::filesystem::path working = std::filesystem::current_path(error);
#ifdef PTG_RESOURCE_DIR
		const std::filesystem::path fallback = PTG_RESOURCE_DIR;
#else
		const std::filesystem::path fallback;
#endif
		const std::optional<std::filesystem::path> dir = FindResourceDir(ExecutableDir(argv0), working, fallback);
		if (!dir) {
			std::cout << "[ERROR] Cannot find res/ next to the executable, in the working directory or in " << fallback.string() << std::endl;
			return false;
		}
		std::filesystem::current_path(*dir, error);
		if (error) {
			std::cout << "[ERROR] Cannot enter " << dir->string() << ": " << error.message() << std::endl;
			return false;
		}
		return true;
	}
}
