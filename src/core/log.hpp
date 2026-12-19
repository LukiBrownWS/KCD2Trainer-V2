#pragma once
#include <string>

namespace kt::log {

// Opens %LOCALAPPDATA%\KCD2Trainer-V2\logs\trainer.log (truncated at start).
void open(const std::wstring& path);
void write(const char* level, const std::string& text);
void close();
std::wstring path();

inline void info(const std::string& t) { write("INFO", t); }
inline void warn(const std::string& t) { write("WARN", t); }
inline void error(const std::string& t) { write("ERROR", t); }

}  // namespace kt::log
