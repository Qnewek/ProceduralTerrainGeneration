#pragma once

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

using CancelToken = std::shared_ptr<std::atomic<bool>>;

inline bool IsCancelled(const std::atomic<bool>* cancel)
{
	return cancel && cancel->load(std::memory_order_relaxed);
}

//At most one background generation task at a time. The task must work only on data it owns
//(copied or moved into it), so nothing is shared with the main thread until the result is taken.
//Destruction and restart signal cooperative cancellation before waiting for the running task.
template<typename Result>
class GenerationJob
{
public:
	GenerationJob() = default;
	~GenerationJob() { Cancel(); }
	GenerationJob(const GenerationJob&) = delete;
	GenerationJob& operator=(const GenerationJob&) = delete;

	void Cancel()
	{
		if (cancelToken) {
			cancelToken->store(true, std::memory_order_relaxed);
		}
	}

	//Runs fn() or fn(CancelToken) on a new thread; cancels and waits if a previous task is still running
	template<typename F>
	void Start(F&& fn)
	{
		Cancel();
		if (future.valid()) {
			future.wait();
		}
		auto token = std::make_shared<std::atomic<bool>>(false);
		cancelToken = token;
		if constexpr (std::is_invocable_v<F, CancelToken>) {
			future = std::async(std::launch::async, std::forward<F>(fn), std::move(token));
		}
		else {
			future = std::async(std::launch::async, std::forward<F>(fn));
		}
	}

	//true from Start until the result has been taken
	bool IsRunning() const { return future.valid(); }

	//Returns the result once the task has finished (exactly once), std::nullopt otherwise. Never blocks
	std::optional<Result> TryTake()
	{
		if (!future.valid() || future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
			return std::nullopt;
		}
		cancelToken.reset();
		return future.get();
	}

private:
	CancelToken cancelToken;
	std::future<Result> future;
};
