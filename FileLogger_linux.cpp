#include "FileLogger.h"
#include <cstdio>
#include <mutex>
#include <unistd.h>
#include <libgen.h>
#include <cstring>
#include <cstdarg>
#include <string>

static std::mutex g_logMutex;
static std::string g_logPath;
static FILE* g_logFile = nullptr;

void InitLogger() {
    char exePath[512] = {};
    readlink("/proc/self/exe", exePath, sizeof(exePath) - 1);
    char* exeDir = dirname(exePath);
    g_logPath = std::string(exeDir) + "/osdp_debug.log";
}

void LogWrite(const char* msg) {
    if (g_logPath.empty()) return;

    std::lock_guard<std::mutex> lock(g_logMutex);
    if (!g_logFile) g_logFile = fopen(g_logPath.c_str(), "a");
    if (g_logFile) {
        fputs(msg, g_logFile);
        fputs("\n", g_logFile);
        fflush(g_logFile);
    }
}

void LogWriteFmt(const char* fmt, ...) {
    char buf[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    LogWrite(buf);
}
