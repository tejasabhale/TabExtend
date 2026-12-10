#pragma once

#include <string>
#include <mutex>
#include <fstream>

namespace tabextend {

enum class LogLevel {
    Debug,
    Info,
    Warn,
    Error
};

class Logger {
public:
    static Logger& instance();

    void init(const std::string& filePath);
    void log(LogLevel level, const std::string& module, const std::string& message);

private:
    Logger() = default;
    std::mutex mutex_;
    std::ofstream file_;
    bool initialized_ = false;
};

#define TE_LOG_INFO(mod, msg)  tabextend::Logger::instance().log(tabextend::LogLevel::Info, mod, msg)
#define TE_LOG_WARN(mod, msg)  tabextend::Logger::instance().log(tabextend::LogLevel::Warn, mod, msg)
#define TE_LOG_ERROR(mod, msg) tabextend::Logger::instance().log(tabextend::LogLevel::Error, mod, msg)

} // namespace tabextend
