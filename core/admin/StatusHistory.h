#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/admin/ServerAdmin.h"

namespace spyhop {

// The last values of one measurement, for a small chart
class MeasurementSeries {
public:
	static constexpr size_t kMaxCount = 60;

	struct Sample {
		double seconds;
		double value;
	};

	void Add(double seconds, double value);
	const std::vector<Sample>& Samples() const { return fSamples; }

private:
	std::vector<Sample> fSamples;
};


// Turns the counters of SHOW GLOBAL STATUS, read again and again, into what the status page shows. Most counters only
// grow, so a rate is the difference between two readings.
class StatusHistory {
public:
	// seconds comes from a clock that is never set back
	void Add(const ServerValues& values, double seconds);

	const ServerValues& Values() const { return fValues; }

	// 0 for a counter that this server does not have
	int64_t Number(const std::string& name) const;

	const MeasurementSeries& QueriesPerSecond() const { return fQueries; }
	const MeasurementSeries& BytesReceivedPerSecond() const { return fReceived; }
	const MeasurementSeries& BytesSentPerSecond() const { return fSent; }
	const MeasurementSeries& ConnectedThreads() const { return fThreads; }

	// "1 d 02:03:04"
	std::string UptimeText() const;

	// How many reads of InnoDB pages needed no disk, in percent. Empty when nothing was read yet.
	std::optional<double> BufferPoolHitRate() const;

private:
	ServerValues fValues;
	std::optional<double> fLastSeconds;
	MeasurementSeries fQueries;
	MeasurementSeries fReceived;
	MeasurementSeries fSent;
	MeasurementSeries fThreads;
};


// How often a page reads its content again
namespace RefreshInterval {

// A second to an hour
constexpr int kMinSeconds = 1;
constexpr int kMaxSeconds = 3600;

// The choices in seconds, with the one in use among them
std::vector<int> Choices(int current);

// Brings a number from the settings file into the allowed range
int Clamp(int seconds);

} // namespace RefreshInterval

} // namespace spyhop
