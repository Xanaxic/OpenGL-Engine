#include "engine/core/logger.h"

#include <iostream>
#include <mutex>

namespace engine::core {

namespace {

std::vector<LogEntry>& storage() {
    static std::vector<LogEntry> entries;
    return entries;
}

std::mutex& storageMutex() {
    static std::mutex mutex;
    return mutex;
}

const char* toString(const LogLevel level) {
    switch (level) {
        case LogLevel::Info:
            return "INFO";
        case LogLevel::Warning:
            return "WARN";
        case LogLevel::Error:
            return "ERROR";
    }

    return "INFO";
}

}  // namespace

void Logger::info(const std::string& message) {
    log(LogLevel::Info, message);
}

void Logger::warning(const std::string& message) {
    log(LogLevel::Warning, message);
}

void Logger::error(const std::string& message) {
    log(LogLevel::Error, message);
}

const std::vector<LogEntry>& Logger::entries() {
    return storage();
}

void Logger::clear() {
    std::lock_guard<std::mutex> lock(storageMutex());
    storage().clear();
}

void Logger::log(const LogLevel level, const std::string& message) {
    std::lock_guard<std::mutex> lock(storageMutex());
    storage().push_back({level, message});

    std::ostream& stream = level == LogLevel::Error ? std::cerr : std::cout;
    stream << "[" << toString(level) << "] " << message << '\n';
}

}  // namespace engine::core
