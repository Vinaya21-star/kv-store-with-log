#include "record.h"

#include <cassert>

#include "crc32.h"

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
  std::string fields;  // the header fields covered by the checksum
  fields.push_back(static_cast<char>(type));
  put_u32(fields, static_cast<std::uint32_t>(key.size()));
  put_u32(fields, static_cast<std::uint32_t>(value.size()));

  put_u32(out, crc32(value, crc32(key, crc32(fields))));
  out.append(fields);
  out.append(key);
  out.append(value);
}

RecordHeader decode_header(std::string_view bytes) {
  assert(bytes.size() >= kHeaderSize);
  RecordHeader header;
  header.checksum = get_u32(bytes.substr(0, 4));
  header.type = static_cast<std::uint8_t>(bytes[4]);
  header.key_size = get_u32(bytes.substr(5, 4));
  header.value_size = get_u32(bytes.substr(9, 4));
  return header;
}

std::uint32_t compute_checksum(std::string_view header_bytes, std::string_view body) {
  assert(header_bytes.size() == kHeaderSize);
  return crc32(body, crc32(header_bytes.substr(4)));
}
