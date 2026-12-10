#include "diagnostics/Logger.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <windows.h>

namespace tabextend {

Logger& Logger::instance() {
    static Logger inst;
    return inst;
}

void Logger::init(const std::string& filePath) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_) return;
    file_.open(filePath, std::ios::out | std::ios::app);
    initialized_ = true;
}

void Logger::log(LogLevel level, const std::string& module, const std::string& message) {
    std::lock_guard<std::mutex> lock(mutex_);

    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tmBuf{};
    localtime_s(&tmBuf, &t);

    const char* lvlStr = "INFO";
    switch (level) {
        case LogLevel::Debug: lvlStr = "DEBUG"; break;
        case LogLevel::Info:  lvlStr = "INFO";  break;
        case LogLevel::Warn:  lvlStr = "WARN";  break;
        case LogLevel::Error: lvlStr = "ERROR"; break;
    }

    std::ostringstream oss;
    oss << std::put_time(&tmBuf, "%Y-%m-%d %H:%M:%S")
        << " [" << lvlStr << "]"
        << " [" << module << "] "
        << message << "\n";

    std::string line = oss.str();
    OutputDebugStringA(line.c_str());
    if (file_.is_open()) {
        file_ << line;
        file_.flush();
    }
}

} // namespace tabextend
