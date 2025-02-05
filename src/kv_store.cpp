#include "kv_store.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace {

[[noreturn]] void throw_errno(const std::string& what) {
  throw std::system_error(errno, std::generic_category(), what);
}

UniqueFd open_file(const std::string& path, int flags) {
  UniqueFd fd(::open(path.c_str(), flags | O_CLOEXEC, 0644));
  if (fd.get() < 0) throw_errno("cannot open " + path);
  return fd;
}

std::uint64_t file_size(int fd) {
  struct stat info {};
  if (::fstat(fd, &info) != 0) throw_errno("cannot read the size of the log");
  return static_cast<std::uint64_t>(info.st_size);
}

// write() may store only part of the data, so repeat until all of it is stored.
// Returns false, with errno set, on failure.
bool write_all(int fd, std::string_view bytes) {
  while (!bytes.empty()) {
    const ssize_t written = ::write(fd, bytes.data(), bytes.size());
    if (written < 0) {
      if (errno == EINTR) continue;  // interrupted by a signal: nothing was written
      return false;
    }
    bytes.remove_prefix(static_cast<std::size_t>(written));
  }
  return true;
}

// Waits until the drive has stored the file. Returns false, with errno set, on
// failure.
bool sync_file(int fd) {
#ifdef __APPLE__
  // On macOS, fsync() leaves the data in the drive's own cache.
  return ::fcntl(fd, F_FULLFSYNC) == 0;
#else
  return ::fsync(fd) == 0;
#endif
}

// Fills all of `buffer`. The caller has checked that the file is long enough, so
// a short read is a failing drive, not the end of the log.
void read_exactly(std::istream& in, std::string& buffer) {
  in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
  if (!in) throw std::runtime_error("cannot read the log");
}

}  // namespace

KvStore::KvStore(const std::string& folder, SyncMode mode, std::uint32_t sync_every)
    : mode_(mode), sync_every_(sync_every), log_path_(folder + "/log") {
  if (sync_every == 0) throw std::invalid_argument("sync_every must be at least 1");
  // A new file or folder is an entry in the folder above it. That entry needs its
  // own sync, or a power cut can lose the whole file, however well it was synced.
  if (::mkdir(folder.c_str(), 0755) == 0) {
    const UniqueFd parent = open_file(folder + "/..", O_RDONLY | O_DIRECTORY);
    if (!sync_file(parent.get())) throw_errno("cannot sync the folder above " + folder);
  } else if (errno != EEXIST) {
    throw_errno("cannot create " + folder);
  }
  // Before touching anything else, make sure no other process is using the files.
  // The system releases the lock when the process ends, however it ends. The lock
  // file itself is never deleted: a process could then lock the deleted file
  // while another one locks a new file with the same name.
  lock_fd_ = open_file(folder + "/lock", O_RDWR | O_CREAT);
  if (::flock(lock_fd_.get(), LOCK_EX | LOCK_NB) != 0) {
    if (errno == EWOULDBLOCK) {
      throw std::runtime_error("the database in " + folder + " is already open");
    }
    throw_errno("cannot lock " + folder);
  }
  folder_fd_ = open_file(folder, O_RDONLY | O_DIRECTORY);
  log_fd_ = open_file(log_path_, O_RDWR | O_CREAT | O_APPEND);
  recover();

  // Done on every opening, not only when the log is new: an earlier process may
  // have died after creating or writing the log but before syncing it.
  sync_log();
  if (!sync_file(folder_fd_.get())) throw_errno("cannot sync " + folder);
}

KvStore::~KvStore() {
  if (unsynced_writes_ > 0 && !refuse_writes_) sync_file(log_fd_.get());
}

void KvStore::recover() {
  const std::uint64_t log_size = file_size(log_fd_.get());
  std::ifstream log(log_path_, std::ios::binary);
  std::uint64_t offset = 0;
  std::string header_bytes(kHeaderSize, '\0');
  std::string body;
  const auto where = [&] {
    return " at byte " + std::to_string(offset) + " of " + log_path_;
  };

  // Leaves the loop early, with `offset` at the end of the last valid record,
  // when the last write turns out to be half-finished.
  while (offset < log_size) {
    const std::uint64_t remaining = log_size - offset;
    if (remaining < kHeaderSize) break;
    read_exactly(log, header_bytes);
    const RecordHeader header = decode_header(header_bytes);
    if (header.record_size() > remaining) break;

    // Check the sizes before reserving memory for them. Sizes that put() would
    // have refused mean the same as a bad checksum.
    bool valid = header.sizes_within_limits();
    if (valid) {
      body.resize(header.key_size + header.value_size);
      read_exactly(log, body);
      valid = compute_checksum(header_bytes, body) == header.checksum;
    }
    if (!valid) {
      const bool is_last_record = header.record_size() == remaining;
      if (is_last_record) break;
      throw DamagedLogError("damaged record" + where());
    }

    std::string key = body.substr(0, header.key_size);
    if (header.type == static_cast<std::uint8_t>(RecordType::Put)) {
      data_.insert_or_assign(std::move(key), body.substr(header.key_size));
    } else if (header.type == static_cast<std::uint8_t>(RecordType::Delete)) {
      data_.erase(key);
    } else {
      // The checksum is right, so this was written on purpose, by something else.
      throw DamagedLogError("unknown record type" + where());
    }
    offset += header.record_size();
  }

  // Without this, the next record would land after the half-finished one, which
  // would then look like damage in the middle of the log.
  log_size_ = offset;
  discarded_bytes_ = log_size - offset;
  if (discarded_bytes_ > 0 &&
      ::ftruncate(log_fd_.get(), static_cast<off_t>(offset)) != 0) {
    throw_errno("cannot cut off the half-finished write in " + log_path_);
  }
}

void KvStore::append(RecordType type, std::string_view key, std::string_view value) {
  if (refuse_writes_) {
    throw WritesRefusedError("writes are refused after an earlier failure; reopen the store");
  }
  std::string record;
  record.reserve(kHeaderSize + key.size() + value.size());
  encode_record(record, type, key, value);
  if (!write_all(log_fd_.get(), record)) {
    const int write_error = errno;  // ftruncate may replace it
    // Part of the record may be stored, for example when the disk is full. Cut
    // it off, or the next record would land after it and look like damage.
    if (::ftruncate(log_fd_.get(), static_cast<off_t>(log_size_)) != 0) {
      refuse_writes_ = true;
    }
    throw std::system_error(write_error, std::generic_category(),
                            "cannot write to the log");
  }
  log_size_ += record.size();

  if (mode_ == SyncMode::Always) {
    sync_log();
  } else if (mode_ == SyncMode::EveryN) {
    ++unsynced_writes_;
    if (unsynced_writes_ == sync_every_) sync_log();
  }
}

void KvStore::sync_log() {
  if (!sync_file(log_fd_.get())) {
    // Trying again isn't safe: the system may have dropped the data that it
    // couldn't store, and a second fsync() would then wrongly report success.
    refuse_writes_ = true;
    throw_errno("cannot sync the log");
  }
  unsynced_writes_ = 0;
}

void KvStore::put(std::string_view key, std::string_view value) {
  if (key.empty() || key.size() > kMaxKeySize) {
    throw std::invalid_argument("a key must be 1 to 1024 bytes");
  }
  if (value.size() > kMaxValueSize) {
    throw std::invalid_argument("a value can be at most 1048576 bytes");
  }
  // Copy before logging, so running out of memory here leaves the log unchanged.
  std::string stored_key(key);
  std::string stored_value(value);

  append(RecordType::Put, key, value);
  data_.insert_or_assign(std::move(stored_key), std::move(stored_value));
}

std::optional<std::string> KvStore::get(std::string_view key) const {
  const auto found = data_.find(std::string(key));
  if (found == data_.end()) return std::nullopt;
  return found->second;
}

bool KvStore::del(std::string_view key) {
  const auto found = data_.find(std::string(key));
  if (found == data_.end()) return false;
  append(RecordType::Delete, key, {});
  data_.erase(found);
  return true;
}
