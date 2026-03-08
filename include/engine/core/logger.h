#pragma once

#include <string>
#include <vector>

namespace engine::core {

enum class LogLevel {
    Info,
    Warning,
    Error,
};

struct LogEntry {
    LogLevel level;
    std::string message;
};

class Logger {
public:
    static void info(const std::string& message);
    static void warning(const std::string& message);
    static void error(const std::string& message);

    static const std::vector<LogEntry>& entries();
    static void clear();

private:
    static void log(LogLevel level, const std::string& message);
};

}  // namespace engine::core
