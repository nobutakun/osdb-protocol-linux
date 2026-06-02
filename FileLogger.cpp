#include "pch.h"
#include "FileLogger.h"
#include <fstream>
#include <mutex>
#include <chrono>
#include <ctime>
#include <string>
#include <cstdarg>
#include <cstdio>
#include <windows.h>

static std::ofstream g_logFile;
static std::mutex    g_logMutex;

void InitLogger() {
    char exePath[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exePath, MAX_PATH);
    std::string path(exePath);
    auto pos = path.find_last_of("\\/");
    path = (pos != std::string::npos) ? path.substr(0, pos + 1) : "";
    path += "osdp_debug.log";

    std::lock_guard<std::mutex> lk(g_logMutex);
    g_logFile.open(path, std::ios::app);
    if (g_logFile.is_open()) {
        g_logFile << "\n========== SESSION START ==========\n";
        g_logFile.flush();
    }
}

void LogWrite(const char* msg) {
    std::lock_guard<std::mutex> lk(g_logMutex);
    if (!g_logFile.is_open()) return;

    auto now = std::chrono::system_clock::now();
    auto t   = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    localtime_s(&tm, &t);
    char ts[20];
    strftime(ts, sizeof(ts), "%H:%M:%S", &tm);

    g_logFile << "[" << ts << "] " << msg << "\n";
    g_logFile.flush();
}

void LogWriteFmt(const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    LogWrite(buf);
}
