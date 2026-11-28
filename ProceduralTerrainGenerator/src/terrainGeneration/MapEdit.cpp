#include "MapEdit.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "GridOps.h"

namespace mapedit {
	namespace {
		//Box blur along one contiguous line of count values, the edge value repeated outside; src and dst may alias
		void BlurLine(const float* src, float* dst, int count, int radius, std::vector<float>& line)
		{
			line.assign(src, src + count);
			auto at = [&](int i) { return static_cast<double>(line[std::clamp(i, 0, count - 1)]); };
			double sum = 0.0;
			for (int i = -radius; i <= radius; i++) {
				sum += at(i);
			}
			const double scale = 1.0 / (2.0 * radius + 1.0);
			for (int i = 0; i < count; i++) {
				dst[i] = static_cast<float>(sum * scale);
				sum += at(i + radius + 1) - at(i - radius);
			}
		}
	}

	void Smooth(HeightField& map, int radius, float strength)
	{
		if (radius <= 0 || strength <= 0.0f || map.Empty()) {
			return;
		}
		const int width = map.GetWidth(), height = map.GetHeight();
		HeightField blurred(width, height);
		gridops::ForEachRowChunk(height, [&](int begin, int end) {
			std::vector<float> line(static_cast<size_t>(width));
			for (int y = begin; y < end; y++) {
				const size_t row = static_cast<size_t>(y) * width;
				BlurLine(map.Data() + row, blurred.Data() + row, width, radius, line);
			}
		});
		gridops::ForEachColumnBlock(blurred, blurred, nullptr,
			[height] { return std::vector<float>(static_cast<size_t>(height)); },
			[&](float* block, int count, std::vector<float>& line) {
				for (int c = 0; c < count; c++) {
					float* column = block + static_cast<size_t>(c) * height;
					BlurLine(column, column, height, radius, line);
				}
			});
		const float s = std::min(strength, 1.0f);
		gridops::ForEachRowChunk(height, [&](int begin, int end) {
			const size_t from = static_cast<size_t>(begin) * width;
			const size_t to = static_cast<size_t>(end) * width;
			for (size_t i = from; i < to; i++) {
				map[i] += (blurred[i] - map[i]) * s;
			}
		});
	}

	void Rescale(HeightField& map, float factor, float offset)
	{
		for (size_t i = 0; i < map.Size(); i++) {
			map[i] = map[i] * factor + offset;
		}
	}

	float ErosionScale(double pixelMetres)
	{
		return static_cast<float>(1.0 / (pixelMetres * erosionTexelsPerUnit));
	}

	size_t History::BytesOf(const Step& step)
	{
		return (step.map ? step.map->Size() * sizeof(float) : 0) + (step.paint ? step.paint->Bytes() : 0) + (step.plants ? step.plants->Bytes() : 0);
	}

	void History::SetLimit(size_t _bytes)
	{
		limit = _bytes;
		Fit();
	}

	void History::Fit()
	{
		for (std::deque<Step>* stack : { &undo, &redo }) {
			while (bytes > limit && !stack->empty()) {
				bytes -= BytesOf(stack->front());
				stack->pop_front();
			}
		}
	}

	bool History::Push(Step before)
	{
		for (const Step& step : redo) {
			bytes -= BytesOf(step);
		}
		redo.clear();
		if (BytesOf(before) > limit) {
			Clear();
			return false;
		}
		bytes += BytesOf(before);
		undo.push_back(std::move(before));
		Fit();
		return true;
	}

	const std::string& History::UndoLabel() const
	{
		static const std::string none;
		return undo.empty() ? none : undo.back().label;
	}

	const std::string& History::RedoLabel() const
	{
		static const std::string none;
		return redo.empty() ? none : redo.back().label;
	}

	std::optional<Restored> History::Move(std::deque<Step>& from, std::deque<Step>& to, HeightField& map, std::optional<float>& seaLevel,
		biomepaint::Layer& paint, placedplants::Layer& plants)
	{
		if (from.empty()) {
			return std::nullopt;
		}
		Step step = std::move(from.back());
		from.pop_back();
		//A swapped layer may have another size (0x0 before the first stroke and after Clear painting)
		bytes -= BytesOf(step);
		Restored restored;
		if (step.map) {
			std::swap(*step.map, map);
			restored.map = true;
		}
		if (step.paint) {
			std::swap(*step.paint, paint);
			restored.paint = true;
		}
		if (step.plants) {
			std::swap(*step.plants, plants);
			restored.plants = true;
		}
		restored.seaLevel = step.seaLevel != seaLevel;
		std::swap(step.seaLevel, seaLevel);
		bytes += BytesOf(step);
		to.push_back(std::move(step));
		Fit();
		return restored;
	}

	std::optional<Restored> History::Undo(HeightField& map, std::optional<float>& seaLevel, biomepaint::Layer& paint, placedplants::Layer& plants)
	{
		return Move(undo, redo, map, seaLevel, paint, plants);
	}

	std::optional<Restored> History::Redo(HeightField& map, std::optional<float>& seaLevel, biomepaint::Layer& paint, placedplants::Layer& plants)
	{
		return Move(redo, undo, map, seaLevel, paint, plants);
	}

	void History::Clear()
	{
		undo.clear();
		redo.clear();
		bytes = 0;
	}

	void History::DropLast()
	{
		if (undo.empty()) {
			return;
		}
		bytes -= BytesOf(undo.back());
		undo.pop_back();
	}
}
