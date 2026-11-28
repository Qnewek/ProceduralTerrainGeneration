#include "doctest/doctest.h"

#include <filesystem>
#include <string>

#include "PathUtf8.h"

TEST_CASE("PathUtf8: text outside ASCII goes to a path and back unchanged")
{
	//"Łódź / mapa ółż.ptgmap" in UTF-8, written as bytes so the source encoding does not matter
	const std::string folder = "\xC5\x81\xC3\xB3\x64\xC5\xBA";
	const std::string file = "mapa \xC3\xB3\xC5\x82\xC5\xBC.ptgmap";
	const std::filesystem::path path = platform::FromUtf8(folder) / platform::FromUtf8(file);
	CHECK(platform::FileNameUtf8(path) == file);
	CHECK(platform::StemUtf8(path) == "mapa \xC3\xB3\xC5\x82\xC5\xBC");
	CHECK(platform::FromUtf8(platform::ToUtf8(path)) == path);
	CHECK(platform::ToUtf8(path.parent_path()) == folder);
}

TEST_CASE("PathUtf8: an empty path is empty text")
{
	CHECK(platform::ToUtf8(std::filesystem::path()).empty());
	CHECK(platform::FromUtf8("").empty());
}
