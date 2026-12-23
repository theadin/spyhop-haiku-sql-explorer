#include "tests/app/CrashReport.h"

#include <OS.h>

#include <cxxabi.h>
#include <dlfcn.h>
#include <signal.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <initializer_list>

namespace {

void
PrintFrame(uintptr_t address)
{
	// The function, and the address inside its file for addr2line
	Dl_info info{};
	if (dladdr(reinterpret_cast<void*>(address), &info) == 0) {
		std::fprintf(stderr, "  %#lx\n", static_cast<unsigned long>(address));
		return;
	}
	int status = -1;
	char* name = info.dli_sname != nullptr ? abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status) : nullptr;
	std::fprintf(stderr, "  %s + %#lx  %s\n", info.dli_fname,
		static_cast<unsigned long>(address - reinterpret_cast<uintptr_t>(info.dli_fbase)),
		status == 0 ? name : info.dli_sname != nullptr ? info.dli_sname : "");
}


void
HandleCrash(int signal, siginfo_t* info, void* context)
{
	thread_info thread;
	get_thread_info(find_thread(nullptr), &thread);
	std::fprintf(stderr, "\nCRASH: signal %d at address %p in thread \"%s\"\n", signal, info->si_addr, thread.name);

	// Haiku's own libraries and our code keep frame pointers, so the callers can be found by following them
	const mcontext_t& registers = static_cast<ucontext_t*>(context)->uc_mcontext;
	PrintFrame(registers.rip);
	uintptr_t frame = registers.rbp;
	const uintptr_t stackBegin = reinterpret_cast<uintptr_t>(thread.stack_base);
	const uintptr_t stackEnd = reinterpret_cast<uintptr_t>(thread.stack_end);
	for (int depth = 0; depth < 40 && frame >= stackBegin && frame + 16 <= stackEnd; depth++) {
		PrintFrame(reinterpret_cast<uintptr_t*>(frame)[1]);
		const uintptr_t next = *reinterpret_cast<uintptr_t*>(frame);
		if (next <= frame)
			break;
		frame = next;
	}
	std::fflush(stderr);
	_exit(3);
}

} // namespace


void
InstallCrashReport()
{
	struct sigaction action{};
	action.sa_sigaction = HandleCrash;
	action.sa_flags = SA_SIGINFO;
	for (const int signal : { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT })
		sigaction(signal, &action, nullptr);
}
