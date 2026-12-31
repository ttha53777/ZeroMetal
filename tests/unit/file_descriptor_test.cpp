#include "zerometal/file_descriptor.hpp"

#include <gtest/gtest.h>
#include <unistd.h>

#include <array>
#include <cstddef>
#include <optional>

namespace {

using zerometal::FileDescriptor;

TEST(FileDescriptor, ClosesOnDestruction) {
  std::array<int, 2> ends{};
  ASSERT_EQ(::pipe(ends.data()), 0);
  const FileDescriptor reader{ends[0]};
  std::optional<FileDescriptor> writer{std::in_place, ends[1]};

  writer.reset();

  // With its only writer closed, the pipe reports end of file.
  std::byte buffer{};
  EXPECT_EQ(::read(reader.get(), &buffer, 1), 0);
}

}  // namespace
