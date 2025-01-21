#pragma once

#include <cstdint>
#include <string_view>

// The common CRC-32 used by zlib, gzip and PNG. To checksum data that is split
// into pieces, pass the result for the earlier pieces as `previous`.
std::uint32_t crc32(std::string_view bytes, std::uint32_t previous = 0);
