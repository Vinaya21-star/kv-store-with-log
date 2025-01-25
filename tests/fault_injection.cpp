#include "fault_injection.h"

#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <filesystem>

namespace {

FaultInjection* active = nullptr;

// Records the call and says whether it should fail.
bool should_fail(const std::string& function, int fd) {
  if (active == nullptr) return false;
  const std::filesystem::path path =
      std::filesystem::read_symlink("/proc/self/fd/" + std::to_string(fd));
  const std::string file =
      std::filesystem::is_directory(path) ? "folder" : path.filename().string();
  const std::string call = function + " " + file;
  active->calls.push_back(call);
  return call == active->fail_on;
}

}  // namespace

FaultInjection::FaultInjection() { active = this; }
FaultInjection::~FaultInjection() { active = nullptr; }

// With --wrap=write, a call to write() goes to __wrap_write(), and
// __real_write() is the original.
extern "C" {

ssize_t __real_write(int fd, const void* data, size_t size);
int __real_fsync(int fd);
int __real_ftruncate(int fd, off_t size);

ssize_t __wrap_write(int fd, const void* data, size_t size) {
  if (should_fail("write", fd)) {
    errno = EIO;
    return -1;
  }
  if (active != nullptr && active->largest_write > 0) {
    size = std::min(size, active->largest_write);
  }
  return __real_write(fd, data, size);
}

int __wrap_fsync(int fd) {
  if (should_fail("fsync", fd)) {
    errno = EIO;
    return -1;
  }
  return __real_fsync(fd);
}

int __wrap_ftruncate(int fd, off_t size) {
  if (should_fail("ftruncate", fd)) {
    errno = EIO;
    return -1;
  }
  return __real_ftruncate(fd, size);
}

}  // extern "C"
