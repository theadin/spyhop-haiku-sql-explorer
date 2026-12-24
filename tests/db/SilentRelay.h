#pragma once

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <climits>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "core/model/ConnectionProfile.h"

// Passes connections on to a server, until it is told to go silent. Then the connections stay open but nothing gets through
// any more, in either direction and without an error, like behind a router that has forgotten them. With a delay it is like
// a server far away: everything takes that much longer in each direction.
class SilentRelay {
public:
	explicit SilentRelay(const spyhop::ConnectionProfile& target, std::chrono::milliseconds delay = {})
		:
		fTarget(target),
		fDelay(delay)
	{
		fListener = socket(AF_INET, SOCK_STREAM, 0);
		sockaddr_in address{};
		address.sin_family = AF_INET;
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		socklen_t size = sizeof(address);
		if (bind(fListener, reinterpret_cast<sockaddr*>(&address), size) != 0 || listen(fListener, 10) != 0
			|| getsockname(fListener, reinterpret_cast<sockaddr*>(&address), &size) != 0)
			throw std::runtime_error("The relay could not listen.");
		fPort = ntohs(address.sin_port);
		fThreads.emplace_back([this] { Accept(); });
	}

	~SilentRelay()
	{
		fIsQuitting = true;
		// The first thread adds the others, so it has to end before the list is used
		fThreads.front().join();
		for (size_t i = 1; i < fThreads.size(); i++)
			fThreads[i].join();
		close(fListener);
	}

	// The same server, reached through the relay
	spyhop::ConnectionProfile
	Profile() const
	{
		spyhop::ConnectionProfile profile = fTarget;
		profile.host = "127.0.0.1";
		profile.port = fPort;
		return profile;
	}

	// The connections that exist now go silent; new ones work
	void SilenceOld() { fSilentCount = fCount.load(); }

	// The new ones go silent too, like when the network is gone
	void SilenceAll() { fSilentCount = INT_MAX; }

	int Count() const { return fCount; }

private:
	static constexpr int kPollTime = 20;

	void
	Accept()
	{
		while (!fIsQuitting) {
			pollfd waiting{ fListener, POLLIN, 0 };
			if (poll(&waiting, 1, kPollTime) <= 0)
				continue;
			const int client = accept(fListener, nullptr, nullptr);
			if (client >= 0)
				fThreads.emplace_back([this, client, index = fCount++] { Pass(client, index); });
		}
	}

	void
	Pass(int client, int index)
	{
		const int server = Connect();
		std::vector<char> buffer(65536);
		bool isOpen = server >= 0;
		while (isOpen && !fIsQuitting) {
			if (index < fSilentCount) {
				std::this_thread::sleep_for(std::chrono::milliseconds(kPollTime));
				continue;
			}
			pollfd ends[] = { { client, POLLIN, 0 }, { server, POLLIN, 0 } };
			if (poll(ends, 2, kPollTime) <= 0)
				continue;
			for (int i = 0; i < 2 && isOpen; i++) {
				if (ends[i].revents == 0 || index < fSilentCount)
					continue;
				const ssize_t size = recv(ends[i].fd, buffer.data(), buffer.size(), 0);
				std::this_thread::sleep_for(fDelay);
				isOpen = size > 0 && SendAll(ends[1 - i].fd, buffer.data(), size, index);
			}
		}
		close(client);
		if (server >= 0)
			close(server);
	}

	bool
	SendAll(int socket, const char* data, ssize_t size, int index)
	{
		while (size > 0 && !fIsQuitting && index >= fSilentCount) {
			pollfd ready{ socket, POLLOUT, 0 };
			if (poll(&ready, 1, kPollTime) <= 0)
				continue;
			const ssize_t sent = send(socket, data, size, MSG_DONTWAIT | MSG_NOSIGNAL);
			if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
				return false;
			if (sent > 0) {
				data += sent;
				size -= sent;
			}
		}
		return true;
	}

	int
	Connect() const
	{
		addrinfo hints{};
		hints.ai_family = AF_INET;
		hints.ai_socktype = SOCK_STREAM;
		addrinfo* found = nullptr;
		if (getaddrinfo(fTarget.host.c_str(), std::to_string(fTarget.port).c_str(), &hints, &found) != 0)
			return -1;
		int result = socket(AF_INET, SOCK_STREAM, 0);
		if (connect(result, found->ai_addr, found->ai_addrlen) != 0) {
			close(result);
			result = -1;
		}
		freeaddrinfo(found);
		return result;
	}

	const spyhop::ConnectionProfile fTarget;
	const std::chrono::milliseconds fDelay;
	int fListener = -1;
	int fPort = 0;
	std::atomic<bool> fIsQuitting{ false };
	std::atomic<int> fCount{ 0 };
	std::atomic<int> fSilentCount{ 0 };
	std::vector<std::thread> fThreads;
};
