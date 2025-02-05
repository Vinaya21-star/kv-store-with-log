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

// An earlier failure left the log in an unknown state, so the store accepts no
// more writes. get() still works. Reopen the store to recover.
class WritesRefusedError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// When a write is forced from the operating system's memory to the drive. This
// only matters for a power cut or a crash of the whole system. If just this
// process dies, the system still has the data in every mode.
enum class SyncMode {
  Always,  // before every put() and del() returns: safest, slowest
  EveryN,  // after every N writes: a power cut may lose the last N - 1
  Never    // whenever the operating system decides
};

// A key-value store that keeps all data in memory. Every change is appended to
// the file `log` in the database folder before it is applied, and the log is
// replayed when the store is opened. A write that a crash cut off is removed from
// the end of the log. Not safe for use from several threads.
//
// Every function throws std::system_error when the operating system reports a
// failure. A put() or del() that throws doesn't change the data in memory.
// If it was the sync that failed, the change may still be there after reopening.
class KvStore {
 public:
  // Opens the database in `folder`, creating the folder if it doesn't exist.
  // Throws DamagedLogError if the log can't be trusted, and std::runtime_error if
  // the database is already open, in this process or another. In every mode, what the
  // log holds is safely on the drive once this returns.
  // `sync_every` is the N of SyncMode::EveryN.
  explicit KvStore(const std::string& folder, SyncMode mode = SyncMode::Always,
                   std::uint32_t sync_every = 100);

  // In EveryN mode, syncs the last few writes. An error can't be reported here.
  ~KvStore();

  KvStore(const KvStore&) = delete;
  KvStore& operator=(const KvStore&) = delete;

  // Throws std::invalid_argument if the key or value is outside the size limits.
  void put(std::string_view key, std::string_view value);

  std::optional<std::string> get(std::string_view key) const;

  // Returns false, and writes nothing, if the key doesn't exist.
  bool del(std::string_view key);

  // Rewrites the log with only the current keys and values. A crash at any point
  // leaves a complete log, either the old or the new one. If this throws, no data
  // is lost, and writes are still accepted unless a sync was what failed.
  void compact();

  std::size_t size() const { return data_.size(); }

  // How much of a half-finished last write was cut off when opening. Usually 0.
  std::uint64_t discarded_bytes() const { return discarded_bytes_; }

 private:
  void recover();
  void check_writes_allowed() const;
  void append(RecordType type, std::string_view key, std::string_view value);
  void sync_log();

  SyncMode mode_;
  std::uint32_t sync_every_;
  std::uint32_t unsynced_writes_ = 0;  // only counted in EveryN mode

  std::string log_path_;
  std::string new_log_path_;  // where compaction builds the next log
  UniqueFd lock_fd_;  // first, so the lock is released after everything else
  UniqueFd folder_fd_;
  UniqueFd log_fd_;
  std::uint64_t log_size_ = 0;  // where the last complete record ends
  std::uint64_t discarded_bytes_ = 0;
  bool refuse_writes_ = false;
  std::unordered_map<std::string, std::string> data_;
};
