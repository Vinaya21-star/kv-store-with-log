#include "kv_store.h"

#include <fcntl.h>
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

}  // namespace

KvStore::KvStore(const std::string& folder) : log_path_(folder + "/log") {
  if (::mkdir(folder.c_str(), 0755) != 0 && errno != EEXIST) {
    throw_errno("cannot create " + folder);
  }
  log_fd_ = open_file(log_path_, O_RDWR | O_CREAT | O_APPEND);
  recover();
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

  while (offset < log_size) {
    const std::uint64_t remaining = log_size - offset;
    if (remaining < kHeaderSize) throw std::runtime_error("incomplete record" + where());
    log.read(header_bytes.data(), static_cast<std::streamsize>(header_bytes.size()));
    const RecordHeader header = decode_header(header_bytes);

    // Check the sizes before reserving memory for them.
    if (header.record_size() > remaining) {
      throw std::runtime_error("incomplete record" + where());
    }
    if (!header.sizes_within_limits()) throw DamagedLogError("damaged record" + where());
    body.resize(header.key_size + header.value_size);
    log.read(body.data(), static_cast<std::streamsize>(body.size()));
    if (!log) throw std::runtime_error("cannot read " + log_path_);
    if (compute_checksum(header_bytes, body) != header.checksum) {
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
}

void KvStore::append(RecordType type, std::string_view key, std::string_view value) {
  std::string record;
  record.reserve(kHeaderSize + key.size() + value.size());
  encode_record(record, type, key, value);
  if (!write_all(log_fd_.get(), record)) throw_errno("cannot write to the log");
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
