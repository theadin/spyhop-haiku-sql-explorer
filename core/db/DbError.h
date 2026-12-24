#pragma once

#include <stdexcept>
#include <string>

namespace spyhop {

// An error reported by the server or by the driver. The numbers of the driver itself start at 2000.
class DbError : public std::runtime_error {
public:
	// The server's number for a statement that was stopped with KILL QUERY
	static constexpr unsigned int kQueryInterrupted = 1317;

	DbError(const std::string& message, unsigned int number)
		:
		std::runtime_error(message),
		fNumber(number)
	{
	}

	unsigned int Number() const { return fNumber; }

	// "Server has gone away" and "Lost connection": the session is over and has to be opened again
	bool IsConnectionLost() const { return fNumber == 2006 || fNumber == 2013; }

private:
	unsigned int fNumber;
};


// The app has stopped waiting for a server that said nothing. The connection is lost.
class NoAnswerError : public DbError {
public:
	explicit NoAnswerError(const std::string& message)
		:
		DbError(message, 2013)
	{
	}
};

} // namespace spyhop
