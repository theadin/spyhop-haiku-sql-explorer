#include "core/db/ServerWait.h"

#include <algorithm>
#include <cerrno>

#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <mysql.h>
#include <openssl/err.h>

namespace spyhop {

namespace {

// How often a waiting thread looks at the signals
constexpr std::chrono::milliseconds kSlice(500);


int
Poll(int socket, bool isRead, int timeout)
{
	pollfd descriptor{};
	descriptor.fd = socket;
	descriptor.events = isRead ? POLLIN : POLLOUT;
	int result = 0;
	do {
		result = poll(&descriptor, 1, timeout);
	} while (result == -1 && errno == EINTR);
	return result;
}

} // namespace


thread_local ServerWait::Scope* ServerWait::sScope = nullptr;


// OpenSSL keeps errors in a list per thread, not per connection, and the driver never empties it. Closing a broken connection
// leaves one there, and the next connection of the thread would be taken for broken as soon as it has to wait.
static void
ForgetOldEncryptionErrors()
{
	ERR_clear_error();
}


// #pragma mark - Scope


ServerWait::Scope::Scope(const Signals& signals, bool isEncrypted, std::optional<std::chrono::seconds> limit)
	:
	fSignals(&signals),
	fIsEncrypted(isEncrypted),
	fLimit(limit),
	fOuter(sScope)
{
	sScope = this;
	ForgetOldEncryptionErrors();
}


ServerWait::Scope::Scope()
	:
	fOuter(sScope)
{
	sScope = this;
	ForgetOldEncryptionErrors();
}


ServerWait::Scope::~Scope()
{
	sScope = fOuter;
}


bool
ServerWait::Scope::IsOver(Clock::time_point now) const
{
	if (fSignals->isAborted)
		return true;
	if (fLimit && now - fSilentSince >= *fLimit)
		return true;

	// After a stop, what counts is the silence since then
	const int64_t stopTime = fSignals->stopTime;
	return stopTime != 0
		&& now - std::max(fSilentSince, Clock::time_point(Clock::duration(stopTime))) >= kStopGrace;
}


// #pragma mark - ServerWait


void
ServerWait::Install(st_mysql* connection)
{
	mysql_optionsv(connection, MARIADB_OPT_IO_WAIT, reinterpret_cast<void*>(&ServerWait::Wait));
}


void
ServerWait::Prepare(st_mysql* connection, bool isEncrypted)
{
	if (!isEncrypted)
		return;

	// When this time is over, the driver calls Wait and then tries again
	timeval slice{};
	slice.tv_usec = std::chrono::microseconds(kSlice).count();
	const int socket = mysql_get_socket(connection);
	setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &slice, sizeof(slice));
	setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &slice, sizeof(slice));
}


// The driver calls this when it cannot read or write now. The result is that of poll(): above 0 means "try again", and
// everything else ends the connection.
int
ServerWait::Wait(int socket, char isRead, int timeout)
{
	Scope* scope = sScope;
	if (scope == nullptr || scope->fSignals == nullptr)
		return Poll(socket, isRead != 0, timeout == 0 ? -1 : timeout);

	// Data has arrived since the last call, unless that was only a moment ago
	Clock::time_point now = Clock::now();
	if (!scope->fLastWait || now - *scope->fLastWait > kSlice * 3 / 2)
		scope->fSilentSince = now;

	while (!scope->IsOver(now)) {
		// The operating system has already waited for a slice, and will again when the driver tries again. isRead cannot be
		// trusted here: the driver also says "read" when it wants to write.
		if (scope->fIsEncrypted) {
			scope->fLastWait = now;
			return 1;
		}

		const int result = Poll(socket, isRead != 0, static_cast<int>(kSlice.count()));
		if (result != 0) {
			scope->fLastWait.reset();
			return result;
		}
		now = Clock::now();
	}

	scope->fHasGivenUp = true;
	errno = ETIMEDOUT;
	return 0;
}

} // namespace spyhop
