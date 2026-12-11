#pragma once
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <mutex>
#include <string_view>

namespace g2d::log {

enum class Level
{
	Debug,
	Info,
	Warn,
	Error
};

inline std::mutex& mutex()
{
	static std::mutex lineMutex;
	return lineMutex;
}

// Optional copy of every line in a file (used by GUI builds that have no console).
inline std::FILE*& fileSink()
{
	static std::FILE* file = nullptr;
	return file;
}

// Opens (truncates) the log file; returns false when it cannot be created.
inline bool setFile(const std::filesystem::path& path)
{
	std::lock_guard lock(mutex());
	if (fileSink()) {
		std::fclose(fileSink());
		fileSink() = nullptr;
	}
#ifdef _WIN32
	fileSink() = _wfopen(path.c_str(), L"w");
#else
	fileSink() = std::fopen(path.c_str(), "w");
#endif
	return fileSink() != nullptr;
}

inline void write(Level level, std::string_view message)
{
	static const char* levelNames[] = {"DEBUG", "INFO ", "WARN ", "ERROR"};
	const auto now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
	const std::string timestamp = std::format("{:%H:%M:%S}", now);
	std::lock_guard lock(mutex());
	for (std::FILE* output : {level >= Level::Warn ? stderr : stdout, fileSink()}) {
		if (output) {
			std::fprintf(output, "[%s] %s %.*s\n", timestamp.c_str(), levelNames[int(level)], int(message.size()),
			             message.data());
			std::fflush(output);
		}
	}
}

template <class... A>
void debug(std::format_string<A...> format, A&&... arguments)
{
	write(Level::Debug, std::format(format, std::forward<A>(arguments)...));
}
template <class... A>
void info(std::format_string<A...> format, A&&... arguments)
{
	write(Level::Info, std::format(format, std::forward<A>(arguments)...));
}
template <class... A>
void warn(std::format_string<A...> format, A&&... arguments)
{
	write(Level::Warn, std::format(format, std::forward<A>(arguments)...));
}
template <class... A>
void error(std::format_string<A...> format, A&&... arguments)
{
	write(Level::Error, std::format(format, std::forward<A>(arguments)...));
}

} // namespace g2d::log
