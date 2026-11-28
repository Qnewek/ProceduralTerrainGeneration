#include "doctest/doctest.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

#include "GenerationJob.h"
#include "Hydrology.h"
#include "LandCover.h"
#include "MapBiomes.h"
#include "MapProject.h"

TEST_CASE("GenerationJob completes zero-arg and token-aware tasks")
{
	GenerationJob<int> job;
	job.Start([] { return 42; });
	while (job.IsRunning()) {
		if (auto result = job.TryTake()) {
			CHECK(*result == 42);
		}
		else {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}

	job.Start([](const CancelToken& cancel) {
		return IsCancelled(cancel.get()) ? -1 : 99;
	});
	while (job.IsRunning()) {
		if (auto result = job.TryTake()) {
			CHECK(*result == 99);
		}
		else {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}
}

TEST_CASE("GenerationJob Cancel signals running task and restarts cleanly")
{
	GenerationJob<int> job;
	std::atomic<bool> started = false;
	job.Start([&](const CancelToken& cancel) {
		started.store(true);
		while (!IsCancelled(cancel.get())) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return 7;
	});
	while (!started.load()) {
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	job.Cancel();
	while (job.IsRunning()) {
		if (auto result = job.TryTake()) {
			CHECK(*result == 7);
		}
		else {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}
}

TEST_CASE("GenerationJob destructor cancels running task cleanly")
{
	std::atomic<bool> started = false;
	std::atomic<bool> sawCancel = false;
	{
		GenerationJob<int> job;
		job.Start([&](const CancelToken& cancel) {
			started.store(true);
			while (!IsCancelled(cancel.get())) {
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
			sawCancel.store(true);
			return 1;
		});
		while (!started.load()) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}
	CHECK(sawCancel.load());
}

TEST_CASE("Core pipelines respect pre-cancelled tokens")
{
	const std::atomic<bool> cancelled{ true };

	HeightField terrain(32, 32);
	std::fill(terrain.Data(), terrain.Data() + terrain.Size(), 10.0f);
	const hydrology::Network net = hydrology::Compute(terrain, glm::vec2(0.0f), 1.0f, 0.0f, rivers::RiverConfig{}, &cancelled);
	CHECK(net.riverCells == 0);
	CHECK(net.lakes == 0);

	const mapbiomes::Settings settings = mapbiomes::Default(0.0f);
	const mapbiomes::ClimateMaps climate = mapbiomes::ComputeClimate(terrain, glm::dvec2(1.0, 1.0), 0.0f, settings, &cancelled);
	CHECK(climate.packed.empty());

	const landcover::ClassMap cover = landcover::Compute({}, 32, 32, std::nullopt, 0, &cancelled);
	CHECK(cover.counts[0] == 0);

	mapproject::Project project;
	project.working = terrain;
	std::vector<uint8_t> serialized;
	std::string error;
	CHECK_FALSE(mapproject::Serialize(project, serialized, error, &cancelled));
	CHECK(error == "Cancelled");
}

TEST_CASE("GenerationJob default state, single take, restart cancellation, and move-only results")
{
	GenerationJob<int> empty;
	CHECK_FALSE(empty.IsRunning());
	CHECK_FALSE(empty.TryTake().has_value());
	empty.Cancel();
	CHECK_FALSE(IsCancelled(nullptr));

	empty.Start([] { return 123; });
	std::optional<int> first;
	while (!first) {
		first = empty.TryTake();
		if (!first) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}
	CHECK(*first == 123);
	CHECK_FALSE(empty.IsRunning());
	CHECK_FALSE(empty.TryTake().has_value());

	std::atomic<bool> started = false;
	std::atomic<bool> sawCancel = false;
	empty.Start([&](const CancelToken& cancel) {
		started.store(true);
		while (!IsCancelled(cancel.get())) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		sawCancel.store(true);
		return 1;
	});
	while (!started.load()) {
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	empty.Start([] { return 2; });
	CHECK(sawCancel.load());
	std::optional<int> second;
	while (!second) {
		second = empty.TryTake();
		if (!second) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}
	CHECK(*second == 2);

	GenerationJob<std::unique_ptr<int>> moveOnly;
	moveOnly.Start([] { return std::make_unique<int>(55); });
	std::optional<std::unique_ptr<int>> ptr;
	while (!ptr) {
		ptr = moveOnly.TryTake();
		if (!ptr) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}
	REQUIRE(*ptr != nullptr);
	CHECK(**ptr == 55);
}
