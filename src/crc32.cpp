#include "crc32.h"

#include <array>

namespace {

// A CRC is the remainder of dividing the data, seen as one long binary number,
// by a fixed polynomial (without carries, so subtracting is XOR). The table
// holds the result of dividing each possible byte, which saves eight steps per
// byte of data.
constexpr std::array<std::uint32_t, 256> make_table() {
  constexpr std::uint32_t kPolynomial = 0xEDB88320;  // bit-reversed form
  std::array<std::uint32_t, 256> table{};
  for (std::uint32_t byte = 0; byte < 256; ++byte) {
    std::uint32_t remainder = byte;
    for (int bit = 0; bit < 8; ++bit) {
      const bool lowest_bit = remainder & 1;
      remainder >>= 1;
      if (lowest_bit) remainder ^= kPolynomial;
    }
    table[byte] = remainder;
  }
  return table;
}

constexpr auto kTable = make_table();

}  // namespace

std::uint32_t crc32(std::string_view bytes, std::uint32_t previous) {
  // Starting from all ones makes leading zero bytes change the result. The
  // final inversion is undone here when continuing from an earlier piece.
  std::uint32_t crc = ~previous;
  for (const char c : bytes) {
    const auto byte = static_cast<unsigned char>(c);
    crc = (crc >> 8) ^ kTable[(crc ^ byte) & 0xff];
  }
  return ~crc;
}
