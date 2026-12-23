#pragma once

#include <chrono>
#include <functional>
#include <memory>

namespace spyhop {

// A thread that runs jobs one after another, for everything that waits for a server or the disk.
//
// Nobody ever waits for the thread itself: when the Worker is deleted, the jobs that have not started are dropped, the
// running one is finished, and the thread ends on its own. A job must therefore hold what it needs by shared pointers.
class Worker {
public:
	Worker();
	~Worker();

	Worker(const Worker&) = delete;
	Worker& operator=(const Worker&) = delete;

	void Post(std::function<void()> job);

	// Runs a job each time nothing else happened for this long
	void SetIdleJob(std::chrono::seconds interval, std::function<void()> job);

private:
	struct State;
	static void Run(const std::shared_ptr<State>& state);

	std::shared_ptr<State> fState;
};


// Runs one job on a thread of its own
void RunInBackground(std::function<void()> job);

} // namespace spyhop
