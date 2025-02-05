#include "fault_injection.h"

#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <filesystem>

namespace {

FaultInjection* active = nullptr;

// Records the call and says whether it should fail.
bool should_fail(const std::string& call) {
  active->calls.push_back(call);
  if (call != active->fail_on) return false;
  errno = EIO;
  return true;
}

std::string name_of(int fd) {
  const std::filesystem::path path =
      std::filesystem::read_symlink("/proc/self/fd/" + std::to_string(fd));
  return std::filesystem::is_directory(path) ? "folder" : path.filename().string();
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
int __real_rename(const char* from, const char* to);

ssize_t __wrap_write(int fd, const void* data, size_t size) {
  if (active == nullptr) return __real_write(fd, data, size);
  if (should_fail("write " + name_of(fd))) return -1;
  if (active->largest_write > 0) {
    size = std::min(size, active->largest_write);
  }
  return __real_write(fd, data, size);
}

int __wrap_fsync(int fd) {
  if (active != nullptr && should_fail("fsync " + name_of(fd))) return -1;
  return __real_fsync(fd);
}

int __wrap_ftruncate(int fd, off_t size) {
  if (active != nullptr && should_fail("ftruncate " + name_of(fd))) return -1;
  return __real_ftruncate(fd, size);
}

int __wrap_rename(const char* from, const char* to) {
  const std::string file = std::filesystem::path(from).filename().string();
  if (active != nullptr && should_fail("rename " + file)) return -1;
  return __real_rename(from, to);
}

}  // extern "C"
