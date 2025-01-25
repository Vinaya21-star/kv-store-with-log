#pragma once

#include <cstddef>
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
