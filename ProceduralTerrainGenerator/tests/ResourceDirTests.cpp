#include "doctest/doctest.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "ResourceDir.h"

namespace {
	//Three empty folders under the temporary directory, removed again at the end of the test
	struct Folders {
		std::filesystem::path root, exe, working, fallback;

		explicit Folders(const std::string& name)
		{
			root = std::filesystem::temp_directory_path() / name;
			std::filesystem::remove_all(root);
			exe = root / "bin";
			working = root / "work";
			fallback = root / "source";
			for (const std::filesystem::path& dir : { exe, working, fallback }) {
				std::filesystem::create_directories(dir);
			}
		}
		~Folders()
		{
			std::error_code error;
			std::filesystem::remove_all(root, error);
		}
	};
}

TEST_CASE("res/ next to the executable comes before the working directory and the source folder")
{
	Folders f("ptg_resource_dir_exe");
	for (const std::filesystem::path& dir : { f.exe, f.working, f.fallback }) {
		std::filesystem::create_directory(dir / "res");
	}
	const auto found = platform::FindResourceDir(f.exe, f.working, f.fallback);
	REQUIRE(found.has_value());
	CHECK(*found == f.exe);
}

TEST_CASE("without res/ next to the executable the working directory, then the source folder holds it")
{
	Folders f("ptg_resource_dir_order");
	std::filesystem::create_directory(f.fallback / "res");
	auto found = platform::FindResourceDir(f.exe, f.working, f.fallback);
	REQUIRE(found.has_value());
	CHECK(*found == f.fallback);

	std::filesystem::create_directory(f.working / "res");
	found = platform::FindResourceDir(f.exe, f.working, f.fallback);
	REQUIRE(found.has_value());
	CHECK(*found == f.working);
}

TEST_CASE("a file named res is not a resource folder, and empty candidates are skipped")
{
	Folders f("ptg_resource_dir_file");
	{
		std::ofstream file(f.exe / "res");
		file << "not a folder";
	}
	CHECK_FALSE(platform::FindResourceDir(f.exe, std::filesystem::path(), f.working).has_value());
	std::filesystem::create_directory(f.working / "res");
	const auto found = platform::FindResourceDir(std::filesystem::path(), std::filesystem::path(), f.working);
	REQUIRE(found.has_value());
	CHECK(*found == f.working);
}

TEST_CASE("the folder of the running executable exists")
{
	const std::filesystem::path dir = platform::ExecutableDir(nullptr);
	REQUIRE_FALSE(dir.empty());
	CHECK(std::filesystem::is_directory(dir));
}
