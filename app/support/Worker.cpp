#include "app/support/Worker.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace spyhop {

struct Worker::State {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<std::function<void()>> jobs;
	std::chrono::seconds idleInterval{ 0 };
	std::function<void()> idleJob;
	bool isQuitting = false;
};


Worker::Worker()
	:
	fState(std::make_shared<State>())
{
	std::thread(Run, fState).detach();
}


Worker::~Worker()
{
	// The dropped jobs are deleted without the lock, because what they hold can be anything
	std::deque<std::function<void()>> dropped;
	{
		std::lock_guard lock(fState->mutex);
		fState->isQuitting = true;
		dropped.swap(fState->jobs);
		fState->idleJob = nullptr;
	}
	fState->changed.notify_all();
}


void
Worker::Post(std::function<void()> job)
{
	{
		std::lock_guard lock(fState->mutex);
		fState->jobs.push_back(std::move(job));
	}
	fState->changed.notify_all();
}


void
Worker::SetIdleJob(std::chrono::seconds interval, std::function<void()> job)
{
	{
		std::lock_guard lock(fState->mutex);
		fState->idleInterval = interval;
		fState->idleJob = std::move(job);
	}
	fState->changed.notify_all();
}


void
Worker::Run(const std::shared_ptr<State>& state)
{
	std::unique_lock lock(state->mutex);
	while (!state->isQuitting) {
		std::function<void()> job;
		if (!state->jobs.empty()) {
			job = std::move(state->jobs.front());
			state->jobs.pop_front();
		} else if (state->idleJob) {
			// Wait for a job, and run the idle job when none came
			if (state->changed.wait_for(lock, state->idleInterval) != std::cv_status::timeout)
				continue;
			if (state->jobs.empty())
				job = state->idleJob;
		} else {
			state->changed.wait(lock);
			continue;
		}

		// Run it without the lock. The job is deleted here too, and with it possibly the Worker this thread belongs to.
		lock.unlock();
		if (job)
			job();
		job = nullptr;
		lock.lock();
	}
}


void
RunInBackground(std::function<void()> job)
{
	std::thread(std::move(job)).detach();
}

} // namespace spyhop
