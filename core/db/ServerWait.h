#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>

struct st_mysql;

namespace spyhop {

// Decides how long the driver waits for a server that says nothing.
//
// A router or firewall can forget a connection without telling anybody. Then no answer ever comes, and Haiku does not give
// up on the connection by itself, so without a limit the waiting thread hangs forever. The driver asks this class each time
// it has to wait. Ending a wait ends the connection too: an answer that comes later could not be told from the next one.
//
// Measured on Haiku R1/beta6: shutdown() on the socket does NOT wake a thread that waits on it. A receive timeout works.
class ServerWait {
public:
	using Clock = std::chrono::steady_clock;

	// What another thread can change while a session waits
	struct Signals {
		// The connection is of no use any more, so stop waiting now
		std::atomic<bool> isAborted{ false };

		// When the user pressed Stop (Clock's count), or 0. From then on the server has kStopGrace to say something.
		std::atomic<int64_t> stopTime{ 0 };
	};

	// How long a server may be silent after a stop. It sends at once when it can, but undoing a large change takes time.
	static constexpr std::chrono::seconds kStopGrace{ 30 };

	// Makes the driver ask this class. Call it before connecting.
	static void Install(st_mysql* connection);

	// Prepares an open connection. With encryption the driver waits inside the operating system, so that has to return often.
	static void Prepare(st_mysql* connection, bool isEncrypted);

	// The rules for everything this thread does with a connection while the object exists. The limit is the time without any
	// data from the server; without one, only the signals end a wait. Scopes can be nested; the innermost one counts.
	class Scope {
	public:
		Scope(const Signals& signals, bool isEncrypted, std::optional<std::chrono::seconds> limit);

		// No rules: the driver's own timeouts count. This is for connecting.
		Scope();
		~Scope();

		Scope(const Scope&) = delete;
		Scope& operator=(const Scope&) = delete;

		// True when a wait was ended by the limit or by a signal
		bool HasGivenUp() const { return fHasGivenUp; }

	private:
		friend class ServerWait;

		bool IsOver(Clock::time_point now) const;

		const Signals* const fSignals = nullptr;
		const bool fIsEncrypted = false;
		const std::optional<std::chrono::seconds> fLimit;
		Scope* const fOuter;

		Clock::time_point fSilentSince{};
		std::optional<Clock::time_point> fLastWait;
		bool fHasGivenUp = false;
	};

private:
	static int Wait(int socket, char isRead, int timeout);
	static thread_local Scope* sScope;
};

} // namespace spyhop
