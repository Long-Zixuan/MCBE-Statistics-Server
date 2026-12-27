#include "api/Logger.h"

#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <utility>

#include "Global.h"

namespace {
std::mutex g_sinkMutex;
Logger::Sink g_sink;
}

void Logger::setSink(Sink sink) {
    std::lock_guard lock(g_sinkMutex);
    g_sink = std::move(sink);
}

void Logger::log(const char* format, ...) {
    char buffer[2048];

    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    Sink sink;
    {
        std::lock_guard lock(g_sinkMutex);
        sink = g_sink;
    }
    if (sink) {
        try {
            sink(std::string(buffer));
        } catch (...) {
            // Logging must never take the game down.
        }
    }

    // Mirror to the mod data directory (same file name as the original mod).
    try {
        std::string const dir = Global::GetDataPath();
        if (!dir.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            std::ofstream file(dir + "\\logs.txt", std::ios::app);
            if (file.is_open()) {
                file << buffer << '\n';
            }
        }
    } catch (...) {
    }
}
