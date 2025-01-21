#include "record.h"

#include <cassert>

namespace {

// Bytes are written one by one instead of copying the integer (or a struct), so
// the file is the same on every CPU and holds no compiler padding.
void put_u32(std::string& out, std::uint32_t number) {
  for (int shift = 0; shift < 32; shift += 8) {
    out.push_back(static_cast<char>((number >> shift) & 0xff));
  }
}

std::uint32_t get_u32(std::string_view bytes) {
  std::uint32_t number = 0;
  for (int i = 0; i < 4; ++i) {
    // Through unsigned char first: a plain char may be negative.
    number |= std::uint32_t{static_cast<unsigned char>(bytes[i])} << (8 * i);
  }
  return number;
}

}  // namespace

void encode_record(std::string& out, RecordType type, std::string_view key,
                   std::string_view value) {
  out.push_back(static_cast<char>(type));
  put_u32(out, static_cast<std::uint32_t>(key.size()));
  put_u32(out, static_cast<std::uint32_t>(value.size()));
  out.append(key);
  out.append(value);
}

RecordHeader decode_header(std::string_view bytes) {
  assert(bytes.size() >= kHeaderSize);
  RecordHeader header;
  header.type = static_cast<std::uint8_t>(bytes[0]);
  header.key_size = get_u32(bytes.substr(1, 4));
  header.value_size = get_u32(bytes.substr(5, 4));
  return header;
}
