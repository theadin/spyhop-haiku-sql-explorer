#include "core/db/QueryProgressText.h"

#include <algorithm>
#include <cstdio>

#include "core/text/NumberText.h"

namespace spyhop::QueryProgressText {

using Kind = RowExpectation::Kind;
using NumberText::Fixed;
using NumberText::WithThousands;
using Phase = QueryRunSnapshot::Phase;

namespace {

// A rate is only shown once rows have been arriving for this long; before that it jumps around
constexpr Seconds kMinimumTimeForRate{ 1 };

// With an estimated total the bar is never full while rows are still arriving
constexpr double kHighestEstimatedPercent = 99;


void
AddPart(std::string& line, const std::string& part)
{
	if (!line.empty())
		line += "  •  ";
	line += part;
}


// Whole numbers for a brisk rate; one decimal when only a few rows arrive per second
std::string
FormatRate(double perSecond)
{
	return Fixed(perSecond, perSecond >= 10 ? 0 : 1);
}


const char*
WordsBeforeTotal(Kind kind)
{
	switch (kind) {
		case Kind::Expected:
			return " of ";
		case Kind::About:
			return " of about ";
		case Kind::UpTo:
			break;
	}
	return " of up to ";
}

} // namespace


QueryProgress
Format(const QueryRunSnapshot& snapshot, int statementNumber, int statementCount)
{
	QueryProgress progress;
	if (statementCount > 1) {
		AddPart(progress.text, "Statement " + WithThousands(std::max(0, statementNumber)) + " of "
			+ WithThousands(statementCount));
	}

	// The server is still working on the statement: all there is to show is how long it has been
	const std::string elapsedText = FormatDuration(snapshot.elapsed) + " elapsed";
	if (snapshot.phase == Phase::WaitingForServer) {
		AddPart(progress.text, "Waiting for the server…");
		AddPart(progress.text, elapsedText);
		return progress;
	}

	// Rows so far, with the expected total while it still makes sense (an estimate that was passed is dropped)
	const bool isFinished = snapshot.phase == Phase::Finished;
	const RowExpectation expectation = snapshot.expectation.value_or(RowExpectation{});
	const bool isTotalUsable = expectation.rows > 0 && snapshot.currentSetRows <= expectation.rows;
	std::string rowsText = WithThousands(snapshot.rowsReceived);
	if (isTotalUsable)
		rowsText += WordsBeforeTotal(expectation.kind) + WithThousands(expectation.rows);
	AddPart(progress.text, isFinished ? "Received " + rowsText + " row(s)" : "Receiving rows…  " + rowsText);
	AddPart(progress.text, FormatSize(snapshot.bytesReceived));

	// The speed, averaged over the time rows have been arriving
	const Seconds receivingFor = snapshot.elapsed - snapshot.executeTime.value_or(Seconds(0));
	const bool hasRate = receivingFor >= kMinimumTimeForRate;
	if (hasRate && snapshot.rowsReceived > 0) {
		const double bytesPerSecond = static_cast<double>(snapshot.bytesReceived) / receivingFor.count();
		AddPart(progress.text, FormatRate(snapshot.rowsReceived / receivingFor.count()) + " rows/s, "
			+ FormatSize(static_cast<uint64_t>(bytesPerSecond)) + "/s");
	}
	AddPart(progress.text, elapsedText);

	// The bar and the time left. A ceiling gives a bar but no time left, because far fewer rows may come.
	if (isTotalUsable) {
		progress.percent = 100.0 * snapshot.currentSetRows / expectation.rows;
		if (expectation.kind == Kind::About && !isFinished)
			progress.percent = std::min(*progress.percent, kHighestEstimatedPercent);

		if (expectation.kind != Kind::UpTo && hasRate && snapshot.currentSetRows > 0 && !isFinished) {
			const double rowsPerSecond = snapshot.currentSetRows / receivingFor.count();
			const Seconds left{ (expectation.rows - snapshot.currentSetRows) / rowsPerSecond };
			AddPart(progress.text, "about " + FormatDuration(left) + " left");
		}
	}
	return progress;
}


std::string
FormatDuration(Seconds duration)
{
	const int64_t total = static_cast<int64_t>(std::max(0.0, duration.count()));
	const int hours = static_cast<int>(total / 3600);
	const int minutes = static_cast<int>(total / 60 % 60);
	const int seconds = static_cast<int>(total % 60);

	char text[32];
	if (hours > 0)
		std::snprintf(text, sizeof(text), "%d:%02d:%02d", hours, minutes, seconds);
	else
		std::snprintf(text, sizeof(text), "%02d:%02d", minutes, seconds);
	return text;
}


std::string
FormatSize(uint64_t bytes)
{
	constexpr double kKilo = 1024;
	const double size = static_cast<double>(bytes);
	if (size < kKilo)
		return std::to_string(bytes) + " B";
	if (size < kKilo * kKilo)
		return Fixed(size / kKilo, 0) + " KB";
	if (size < kKilo * kKilo * kKilo)
		return Fixed(size / (kKilo * kKilo), 1) + " MB";
	return Fixed(size / (kKilo * kKilo * kKilo), 2) + " GB";
}

} // namespace spyhop::QueryProgressText
