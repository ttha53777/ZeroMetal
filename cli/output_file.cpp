#include "output_file.hpp"

#include <filesystem>
#include <stdexcept>
#include <utility>

namespace zerometal::cli {

OutputFile::OutputFile(std::string path) : path_{std::move(path)} {
  if (std::filesystem::exists(path_)) {
    throw std::runtime_error{path_ + " already exists"};
  }
  file_.open(path_);
  if (!file_) {
    throw std::runtime_error{"cannot create " + path_};
  }
}

void OutputFile::write_line(std::string_view line) { file_ << line << '\n'; }

void OutputFile::flush() {
  if (!file_.flush()) {
    throw std::runtime_error{"cannot write to " + path_};
  }
}

}  // namespace zerometal::cli
