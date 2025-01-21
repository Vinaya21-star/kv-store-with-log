#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// The on-disk format of one log record. Numbers are little-endian.
//
//   checksum (4) | type (1) | key size (4) | value size (4) | key | value
//
// The checksum is the CRC-32 of everything after it.

inline constexpr std::size_t kMaxKeySize = 1024;
inline constexpr std::size_t kMaxValueSize = 1024 * 1024;
inline constexpr std::size_t kHeaderSize = 4 + 1 + 4 + 4;

enum class RecordType : std::uint8_t { Put = 1, Delete = 2 };

struct RecordHeader {
  std::uint32_t checksum = 0;
  std::uint8_t type = 0;  // raw byte: it may be damaged, so it isn't a RecordType yet
  std::uint32_t key_size = 0;
  std::uint32_t value_size = 0;

  // 64-bit, so two damaged 4-byte sizes can't overflow the sum.
  std::uint64_t record_size() const {
    return std::uint64_t{kHeaderSize} + key_size + value_size;
  }
  bool sizes_within_limits() const {
    return key_size >= 1 && key_size <= kMaxKeySize && value_size <= kMaxValueSize;
  }
};

// Adds one encoded record to the end of `out`.
void encode_record(std::string& out, RecordType type, std::string_view key,
                   std::string_view value);

// Reads the fixed-size header. `bytes` must hold at least kHeaderSize bytes.
// Nothing is checked here: the caller decides what an invalid header means.
RecordHeader decode_header(std::string_view bytes);

// Computes the checksum of a record from its kHeaderSize header bytes and its
// body (the key followed by the value), to compare with the stored checksum.
std::uint32_t compute_checksum(std::string_view header_bytes, std::string_view body);
