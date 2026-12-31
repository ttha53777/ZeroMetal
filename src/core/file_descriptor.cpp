#include "zerometal/file_descriptor.hpp"

#include <unistd.h>

namespace zerometal {

FileDescriptor::~FileDescriptor() {
  if (fd_ >= 0) {
    ::close(fd_);
  }
}

}  // namespace zerometal
