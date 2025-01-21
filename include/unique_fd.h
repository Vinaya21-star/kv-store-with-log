#pragma once

#include <unistd.h>

#include <utility>

// Owns a file descriptor and closes it. Needed because a constructor that
// throws doesn't run its class's destructor, but does destroy its members.
class UniqueFd {
 public:
  UniqueFd() = default;
  explicit UniqueFd(int fd) : fd_(fd) {}
  ~UniqueFd() {
    if (fd_ >= 0) ::close(fd_);
  }

  UniqueFd(UniqueFd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
  UniqueFd& operator=(UniqueFd&& other) noexcept {
    std::swap(fd_, other.fd_);  // `other` closes the old descriptor
    return *this;
  }

  int get() const { return fd_; }

 private:
  int fd_ = -1;
};
