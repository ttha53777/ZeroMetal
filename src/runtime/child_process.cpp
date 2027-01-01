#include "zerometal/child_process.hpp"

#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <csignal>
#include <system_error>
#include <utility>

#include "zerometal/file_descriptor.hpp"

namespace zerometal {
namespace {

[[noreturn]] void throw_error(int error, const std::string& what) {
  throw std::system_error{error, std::system_category(), "ChildProcess: " + what};
}

/// Runs in the child after fork(), so it may only make async-signal-safe calls. Writes errno to
/// `error_fd` if the program cannot be executed; the descriptor closes by itself if it can.
[[noreturn]] void execute(const char* path, char* const* arguments, pid_t parent, int standard_input,
                          int error_fd) {
  // The parent may have ended before prctl() took effect, in which case no signal would come.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
  if (::prctl(PR_SET_PDEATHSIG, SIGKILL) == 0 && ::getppid() == parent && ::setpgid(0, 0) == 0 &&
      (standard_input < 0 || ::dup2(standard_input, STDIN_FILENO) >= 0)) {
    ::execv(path, arguments);
  }
  const int error = errno;
  // If this fails too, the parent sees a program that exits with 127.
  [[maybe_unused]] const auto written = ::write(error_fd, &error, sizeof(error));
  ::_exit(127);
}

void reap(pid_t pid) noexcept {
  while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
  }
}

}  // namespace

ChildProcess::ChildProcess(const std::string& path, const std::vector<std::string>& arguments,
                           int standard_input) {
  // execv() takes mutable strings, so give it copies. Allocated here because the child must not.
  std::vector<std::string> storage{path};
  storage.insert(storage.end(), arguments.begin(), arguments.end());
  std::vector<char*> argv;
  argv.reserve(storage.size() + 1);
  for (auto& argument : storage) {
    argv.push_back(argument.data());
  }
  argv.push_back(nullptr);

  std::array<int, 2> ends{};
  if (::pipe2(ends.data(), O_CLOEXEC) != 0) {
    throw_error(errno, "cannot create a pipe");
  }
  const FileDescriptor reader{ends[0]};
  std::optional<FileDescriptor> writer{std::in_place, ends[1]};

  const pid_t parent = ::getpid();
  pid_ = ::fork();
  if (pid_ < 0) {
    throw_error(errno, "cannot fork");
  }
  if (pid_ == 0) {
    execute(path.c_str(), argv.data(), parent, standard_input, writer->get());
  }

  // End of file means that the program is running; anything else is the reason it is not.
  writer.reset();
  int error = 0;
  auto size = ::read(reader.get(), &error, sizeof(error));
  while (size < 0 && errno == EINTR) {
    size = ::read(reader.get(), &error, sizeof(error));
  }
  if (size != 0) {
    ::kill(pid_, SIGKILL);
    reap(pid_);
    throw_error(size == sizeof(error) ? error : EIO, "cannot execute " + path);
  }
}

ChildProcess::ChildProcess(ChildProcess&& other) noexcept
    : pid_{std::exchange(other.pid_, -1)}, status_{other.status_} {}

ChildProcess::~ChildProcess() {
  if (pid_ > 0 && !status_) {
    ::kill(pid_, SIGKILL);
    reap(pid_);
  }
}

std::optional<ExitStatus> ChildProcess::poll() {
  if (pid_ < 0 || status_) {
    return status_;
  }
  int status = 0;
  const pid_t result = ::waitpid(pid_, &status, WNOHANG);
  if (result < 0) {
    throw_error(errno, "cannot read the state of a child");
  }
  if (result == pid_) {
    status_ = WIFSIGNALED(status) ? ExitStatus{.signaled = true, .value = WTERMSIG(status)}
                                  : ExitStatus{.signaled = false, .value = WEXITSTATUS(status)};
  }
  return status_;
}

void ChildProcess::signal(int number) {
  // Until the child is reaped its process identifier cannot be reused.
  if (pid_ > 0 && !status_) {
    ::kill(pid_, number);
  }
}

}  // namespace zerometal
