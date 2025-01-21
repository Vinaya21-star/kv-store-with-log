#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "record.h"
#include "unique_fd.h"

// A key-value store that keeps all data in memory. Every change is appended to
// the file `log` in the database folder before it is applied, and the log is
// replayed when the store is opened. Not safe for use from several threads.
//
// Every function throws std::system_error when the operating system reports a
// failure.
class KvStore {
 public:
  // Opens the database in `folder`, creating the folder if it doesn't exist.
  explicit KvStore(const std::string& folder);

  KvStore(const KvStore&) = delete;
  KvStore& operator=(const KvStore&) = delete;

  // Throws std::invalid_argument if the key or value is outside the size limits.
  void put(std::string_view key, std::string_view value);

  std::optional<std::string> get(std::string_view key) const;

  // Returns false, and writes nothing, if the key doesn't exist.
  bool del(std::string_view key);

  std::size_t size() const { return data_.size(); }

 private:
  void recover();
  void append(RecordType type, std::string_view key, std::string_view value);

  std::string log_path_;
  UniqueFd log_fd_;
  std::unordered_map<std::string, std::string> data_;
};
