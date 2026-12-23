#include "app/support/TaskQueue.h"

namespace spyhop {

void
TaskQueue::Post(std::function<void()> task)
{
	bool isFirst;
	{
		std::lock_guard lock(fMutex);
		isFirst = fTasks.empty();
		fTasks.push_back(std::move(task));
	}

	// One message is enough for everything that is waiting
	if (isFirst)
		fTarget.SendMessage(kMessageRunTasks);
}


void
TaskQueue::RunAll()
{
	// The functions run without the lock, because they can post new ones
	std::vector<std::function<void()>> tasks;
	{
		std::lock_guard lock(fMutex);
		tasks.swap(fTasks);
	}
	for (const std::function<void()>& task : tasks)
		task();
}

} // namespace spyhop
