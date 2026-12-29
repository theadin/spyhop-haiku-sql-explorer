#include "core/admin/StatusHistory.h"

#include <algorithm>
#include <charconv>
#include <cstdio>

namespace spyhop {

namespace {

int64_t
NumberIn(const ServerValues& values, const std::string& name)
{
	const auto found = values.find(name);
	int64_t number = 0;
	if (found != values.end())
		std::from_chars(found->second.data(), found->second.data() + found->second.size(), number);
	return number;
}

} // namespace


void
MeasurementSeries::Add(double seconds, double value)
{
	if (fSamples.size() >= kMaxCount)
		fSamples.erase(fSamples.begin());
	fSamples.push_back({ seconds, value });
}


void
StatusHistory::Add(const ServerValues& values, double seconds)
{
	// There is no rate over a restart of the server, because its counters start again
	const bool isRestarted = NumberIn(values, "Uptime") < NumberIn(fValues, "Uptime");
	if (fLastSeconds && !isRestarted && seconds > *fLastSeconds) {
		const auto addRate = [&](MeasurementSeries& series, const char* name) {
			const double change = static_cast<double>(NumberIn(values, name) - NumberIn(fValues, name));
			series.Add(seconds, std::max(0.0, change / (seconds - *fLastSeconds)));
		};
		addRate(fQueries, "Questions");
		addRate(fReceived, "Bytes_received");
		addRate(fSent, "Bytes_sent");
	}
	fThreads.Add(seconds, static_cast<double>(NumberIn(values, "Threads_connected")));
	fValues = values;
	fLastSeconds = seconds;
}


int64_t
StatusHistory::Number(const std::string& name) const
{
	return NumberIn(fValues, name);
}


std::string
StatusHistory::UptimeText() const
{
	const int64_t seconds = Number("Uptime");
	char time[20];
	std::snprintf(time, sizeof(time), "%02d:%02d:%02d", static_cast<int>(seconds / 3600 % 24),
		static_cast<int>(seconds / 60 % 60), static_cast<int>(seconds % 60));
	return (seconds >= 86400 ? std::to_string(seconds / 86400) + " d " : "") + time;
}


std::optional<double>
StatusHistory::BufferPoolHitRate() const
{
	const int64_t requests = Number("Innodb_buffer_pool_read_requests");
	const int64_t diskReads = Number("Innodb_buffer_pool_reads");
	if (requests <= 0)
		return std::nullopt;
	return 100.0 * static_cast<double>(requests - diskReads) / static_cast<double>(requests);
}


std::vector<int>
RefreshInterval::Choices(int current)
{
	std::vector<int> choices = { 1, 2, 5, 10, 30, 60 };
	const auto place = std::lower_bound(choices.begin(), choices.end(), current);
	if (place == choices.end() || *place != current)
		choices.insert(place, current);
	return choices;
}


int
RefreshInterval::Clamp(int seconds)
{
	return std::clamp(seconds, kMinSeconds, kMaxSeconds);
}

} // namespace spyhop
