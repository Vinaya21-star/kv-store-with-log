#pragma once

#include <sys/resource.h>

#include <csignal>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

// Lets a test watch the system calls that change files, and make them fail. The
// linker option --wrap in CMakeLists.txt redirects the calls to here.
//
// Each call has a name made of the function and the file, such as "write log".
// For any folder, the file part is "folder".
struct FaultInjection {
  std::vector<std::string> calls;   // every call so far, in order
  std::string fail_on;              // calls with this name fail with EIO
  std::size_t largest_write = 0;    // if set, write() stores at most this much

  // Turns everything off when a test ends, even if it ends early.
  FaultInjection();
  ~FaultInjection();
  FaultInjection(const FaultInjection&) = delete;
  FaultInjection& operator=(const FaultInjection&) = delete;
};

// Limits the size of files this process can write. A write that crosses the
// limit is stored up to the limit and the next one fails, like on a full disk.
class FileSizeLimit {
 public:
  explicit FileSizeLimit(std::uint64_t bytes) {
    // By default, crossing the limit also kills the process with this signal.
    old_handler_ = std::signal(SIGXFSZ, SIG_IGN);
    ::getrlimit(RLIMIT_FSIZE, &old_limit_);
    rlimit limit = old_limit_;
    limit.rlim_cur = bytes;
    if (::setrlimit(RLIMIT_FSIZE, &limit) != 0) throw std::runtime_error("setrlimit");
  }
  ~FileSizeLimit() {
    ::setrlimit(RLIMIT_FSIZE, &old_limit_);
    std::signal(SIGXFSZ, old_handler_);
  }
  FileSizeLimit(const FileSizeLimit&) = delete;
  FileSizeLimit& operator=(const FileSizeLimit&) = delete;

 private:
  rlimit old_limit_{};
  void (*old_handler_)(int) = SIG_DFL;
};
