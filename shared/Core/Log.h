#pragma once
#include <chrono>
#include <cstdio>
#include <format>
#include <mutex>
#include <string_view>

namespace g2d::log {

enum class Level { Debug, Info, Warn, Error };

inline std::mutex& mutex() {
    static std::mutex m;
    return m;
}

inline void write(Level lvl, std::string_view msg) {
    static const char* names[] = {"DEBUG", "INFO ", "WARN ", "ERROR"};
    auto now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
    std::lock_guard lock(mutex());
    std::FILE* out = lvl >= Level::Warn ? stderr : stdout;
    std::fprintf(out, "[%s] %s %.*s\n", std::format("{:%H:%M:%S}", now).c_str(), names[int(lvl)], int(msg.size()), msg.data());
    std::fflush(out);
}

template <class... A>
void debug(std::format_string<A...> f, A&&... a) {
    write(Level::Debug, std::format(f, std::forward<A>(a)...));
}
template <class... A>
void info(std::format_string<A...> f, A&&... a) {
    write(Level::Info, std::format(f, std::forward<A>(a)...));
}
template <class... A>
void warn(std::format_string<A...> f, A&&... a) {
    write(Level::Warn, std::format(f, std::forward<A>(a)...));
}
template <class... A>
void error(std::format_string<A...> f, A&&... a) {
    write(Level::Error, std::format(f, std::forward<A>(a)...));
}

}  // namespace g2d::log
