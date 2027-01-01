#include <cstdio>
#include <exception>
#include <iostream>
#include <string_view>
#include <vector>

#include "cli.hpp"

int main(int argc, char** argv) {
  try {
    // argv is a C array; this is the single place it is converted to a safe view.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    const std::vector<std::string_view> args(argv + (argc > 0 ? 1 : 0), argv + argc);
    return zerometal::cli::run(args, std::cout, std::cerr);
  } catch (const std::exception& error) {
    std::fputs("zerometal: ", stderr);
    std::fputs(error.what(), stderr);
    std::fputc('\n', stderr);
    return zerometal::cli::exit_failure;
  }
}
