#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>

// A folder for one test, removed with everything in it when the test ends
class TempFolder {
public:
	TempFolder()
	{
		// The time keeps runs apart and the counter keeps the tests of one run apart
		static std::atomic<int> counter{ 0 };
		const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
		fPath = std::filesystem::temp_directory_path()
			/ ("spyhop-test-" + std::to_string(now) + "-" + std::to_string(counter++));
		std::filesystem::create_directories(fPath);
	}

	~TempFolder()
	{
		std::error_code ignored;
		std::filesystem::remove_all(fPath, ignored);
	}

	TempFolder(const TempFolder&) = delete;
	TempFolder& operator=(const TempFolder&) = delete;

	const std::filesystem::path& Path() const { return fPath; }

private:
	std::filesystem::path fPath;
};
