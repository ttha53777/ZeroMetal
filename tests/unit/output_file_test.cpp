#include "output_file.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {

using zerometal::cli::OutputFile;

TEST(OutputFile, WritesLinesToANewFileOnly) {
  const std::string path = ::testing::TempDir() + "zerometal_output_file_test";
  std::filesystem::remove(path);
  OutputFile file{path};
  file.write_line("one");
  file.write_line("two");
  file.flush();

  std::ostringstream written;
  written << std::ifstream{path}.rdbuf();
  EXPECT_EQ(written.str(), "one\ntwo\n");
  EXPECT_THROW(OutputFile{path}, std::runtime_error);
  std::filesystem::remove(path);
}

TEST(OutputFile, ThrowsIfTheFileCannotBeCreated) {
  EXPECT_THROW(OutputFile{::testing::TempDir() + "zerometal-missing/file"}, std::runtime_error);
}

}  // namespace
