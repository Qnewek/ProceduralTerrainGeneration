#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <execution>
#include <numeric>
#include <thread>
#include <vector>

#include "Grid.h"

namespace gridops {
	//Columns are handled in blocks copied to contiguous memory: walking a column of a large map directly misses the cache on every texel
	inline constexpr int columnBlock = 16;

	//Runs fn(begin, end) for chunks partitioning [0, count) on all cores; chunks must not share output data
	template<typename Fn>
	void ForEachRowChunk(int count, const Fn& fn)
	{
		if (count <= 0) {
			return;
		}
		const int hw = std::max(1, static_cast<int>(std::thread::hardware_concurrency()));
		const int chunks = std::min(count, hw * 4);
		std::vector<int> ids(static_cast<size_t>(chunks));
		std::iota(ids.begin(), ids.end(), 0);
		std::for_each(std::execution::par, ids.begin(), ids.end(), [&](int id) {
			const int begin = static_cast<int>(static_cast<int64_t>(id) * count / chunks);
			const int end = static_cast<int>(static_cast<int64_t>(id + 1) * count / chunks);
			fn(begin, end);
		});
	}

	//Runs blockFn(block, count, scratch) on all cores for blocks of columnBlock columns, each block given as count columns of height values
	//one after another; what blockFn leaves in block is written to target. Scratch is created once per parallel chunk.
	template<typename ScratchFactory, typename BlockFn>
	void ForEachColumnBlock(const HeightField& source, HeightField& target, const std::atomic<bool>* cancel, const ScratchFactory& makeScratch,
		const BlockFn& blockFn)
	{
		const int width = source.GetWidth(), height = source.GetHeight();
		const int blocks = (width + columnBlock - 1) / columnBlock;
		ForEachRowChunk(blocks, [&](int begin, int end) {
			if (cancel && cancel->load(std::memory_order_relaxed)) {
				return;
			}
			std::vector<float> block(static_cast<size_t>(columnBlock) * height);
			auto scratch = makeScratch();
			for (int b = begin; b < end; b++) {
				if (cancel && cancel->load(std::memory_order_relaxed)) {
					return;
				}
				const int x = b * columnBlock;
				const int count = std::min(columnBlock, width - x);
				for (int y = 0; y < height; y++) {
					const float* src = source.Data() + static_cast<size_t>(y) * width + x;
					for (int c = 0; c < count; c++) {
						block[static_cast<size_t>(c) * height + y] = src[c];
					}
				}
				blockFn(block.data(), count, scratch);
				for (int y = 0; y < height; y++) {
					float* dst = target.Data() + static_cast<size_t>(y) * width + x;
					for (int c = 0; c < count; c++) {
						dst[c] = block[static_cast<size_t>(c) * height + y];
					}
				}
			}
		});
	}
}
