#pragma once

#include <Messenger.h>

#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace spyhop {

// Runs functions on the thread of a window, for threads that have something to show.
//
// A view or window that waits for answers from other threads owns one, held by a shared pointer, and calls RunAll when it
// receives kMessageRunTasks. The other thread keeps the shared pointer and posts to it. When the view is gone meanwhile,
// nobody calls RunAll any more, so a posted function may use the view without checking that it still exists.
class TaskQueue {
public:
	static constexpr uint32 kMessageRunTasks = 'rtsk';

	// The handler must already belong to a window
	explicit TaskQueue(const BMessenger& target) : fTarget(target) {}

	// Any thread
	void Post(std::function<void()> task);

	// The window's thread
	void RunAll();

private:
	const BMessenger fTarget;
	std::mutex fMutex;
	std::vector<std::function<void()>> fTasks;
};

} // namespace spyhop
