#pragma once

#include <fstream>
#include <string>
#include <string_view>

namespace zerometal::cli {

/// A new file that is written line by line during a run.
class OutputFile {
 public:
  /// Throws std::runtime_error if the file exists or cannot be created.
  explicit OutputFile(std::string path);

  void write_line(std::string_view line);

  /// Hands the lines written so far to the system, so that they survive if this process is killed. Throws
  /// std::runtime_error if any could not be written.
  void flush();

  [[nodiscard]] const std::string& path() const noexcept { return path_; }

 private:
  std::string path_;
  std::ofstream file_;
};

}  // namespace zerometal::cli
