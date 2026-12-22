#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>

#include "record.h"
#include "unique_fd.h"

// The log holds something that no interrupted write can explain. Opening fails
// and the file is left as it is, so nothing that could still be saved is lost.
class DamagedLogError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// A key-value store that keeps all data in memory. Every change is appended to
// the file `log` in the database folder before it is applied, and the log is
// replayed when the store is opened. A write that a crash cut off is removed from
// the end of the log. Not safe for use from several threads.
//
// Every function throws std::system_error when the operating system reports a
// failure.
class KvStore {
 public:
  // Opens the database in `folder`, creating the folder if it doesn't exist.
  // Throws DamagedLogError if the log can't be trusted.
  explicit KvStore(const std::string& folder);

  KvStore(const KvStore&) = delete;
  KvStore& operator=(const KvStore&) = delete;

  // Throws std::invalid_argument if the key or value is outside the size limits.
  void put(std::string_view key, std::string_view value);

  std::optional<std::string> get(std::string_view key) const;

  // Returns false, and writes nothing, if the key doesn't exist.
  bool del(std::string_view key);

  std::size_t size() const { return data_.size(); }

  // How much of a half-finished last write was cut off when opening. Usually 0.
  std::uint64_t discarded_bytes() const { return discarded_bytes_; }

 private:
  void recover();
  void append(RecordType type, std::string_view key, std::string_view value);

  std::string log_path_;
  UniqueFd log_fd_;
  std::uint64_t discarded_bytes_ = 0;
  std::unordered_map<std::string, std::string> data_;
};
