#pragma once

// Simple thread-safe file logger — usable from native and /clr translation units.
void InitLogger();                        // call once at startup; writes to <exe_dir>\osdp_debug.log
void LogWrite(const char* msg);
void LogWriteFmt(const char* fmt, ...);   // printf-style
