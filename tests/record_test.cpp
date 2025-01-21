#include "record.h"

#include <gtest/gtest.h>

using namespace std::string_literals;

TEST(Record, PutHasTheDocumentedBytes) {
  std::string out;
  encode_record(out, RecordType::Put, "ab", "xyz");
  EXPECT_EQ(out, "\x3f\x13\xd7\x34"  // zlib's CRC-32 of the lines below
                 "\x01"
                 "\x02\0\0\0"
                 "\x03\0\0\0"
                 "abxyz"s);
}

TEST(Record, DeleteHasNoValue) {
  std::string out;
  encode_record(out, RecordType::Delete, "k", "");
  EXPECT_EQ(out, "\xd8\x14\x64\x2a"
                 "\x02\x01\0\0\0\0\0\0\0k"s);
}

TEST(Record, HeaderRoundTrip) {
  const std::string key = "key\0with zero"s;
  const std::string value(70'000, '\xff');  // needs three bytes of the size field
  std::string out;
  encode_record(out, RecordType::Put, key, value);

  const RecordHeader header = decode_header(out);
  EXPECT_EQ(header.type, 1);
  EXPECT_EQ(header.key_size, key.size());
  EXPECT_EQ(header.value_size, value.size());
  EXPECT_EQ(header.record_size(), out.size());
  EXPECT_EQ(header.checksum, compute_checksum(out.substr(0, kHeaderSize), key + value));
  EXPECT_EQ(out.substr(kHeaderSize, header.key_size), key);
  EXPECT_EQ(out.substr(kHeaderSize + header.key_size), value);
}

TEST(Record, RecordsAreAppendedBackToBack) {
  std::string out;
  encode_record(out, RecordType::Put, "a", "1");
  const std::size_t first_size = out.size();
  encode_record(out, RecordType::Delete, "a", "");
  EXPECT_EQ(decode_header(out).record_size(), first_size);
  EXPECT_EQ(decode_header(std::string_view(out).substr(first_size)).type, 2);
}

TEST(Record, SizeLimits) {
  const auto within = [](std::uint32_t key_size, std::uint32_t value_size) {
    return RecordHeader{0, 1, key_size, value_size}.sizes_within_limits();
  };
  EXPECT_FALSE(within(0, 0));
  EXPECT_TRUE(within(1, 0));
  EXPECT_TRUE(within(kMaxKeySize, kMaxValueSize));
  EXPECT_FALSE(within(kMaxKeySize + 1, 0));
  EXPECT_FALSE(within(1, kMaxValueSize + 1));
}

TEST(Record, LargestSizesDoNotOverflow) {
  const RecordHeader header{0, 1, 0xffffffff, 0xffffffff};
  EXPECT_EQ(header.record_size(), 2 * 0xffffffffULL + kHeaderSize);
}
