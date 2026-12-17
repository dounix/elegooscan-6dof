#pragma once

#include <mutex>
#include <string>

namespace elegoo6dof {

enum class LogLevel {
  Debug = 0,
  Info = 1,
  Warn = 2,
  Error = 3,
};

class Logger {
 public:
  static Logger& Get();

  bool Open(const std::wstring& path, const std::string& level);
  void SetLevel(const std::string& level);
  void Close();

  void Write(LogLevel level, const char* fmt, ...);

 private:
  Logger() = default;
  std::mutex mutex_;
  void* file_ = nullptr;  // FILE*
  LogLevel minLevel_ = LogLevel::Info;
};

}  // namespace elegoo6dof

#define LOG_DBG(...) \
  ::elegoo6dof::Logger::Get().Write(::elegoo6dof::LogLevel::Debug, __VA_ARGS__)
#define LOG_INF(...) \
  ::elegoo6dof::Logger::Get().Write(::elegoo6dof::LogLevel::Info, __VA_ARGS__)
#define LOG_WRN(...) \
  ::elegoo6dof::Logger::Get().Write(::elegoo6dof::LogLevel::Warn, __VA_ARGS__)
#define LOG_ERR(...) \
  ::elegoo6dof::Logger::Get().Write(::elegoo6dof::LogLevel::Error, __VA_ARGS__)
