#include "kv_store.h"
#include "test_util.h"

using namespace std::string_literals;

namespace {

struct Record {
  RecordType type;
  std::string key;
  std::string value;
};

std::string encode(const Record& record) {
  std::string bytes;
  encode_record(bytes, record.type, record.key, record.value);
  return bytes;
}

// Opening must fail and must not touch the file.
void expect_damaged(const TempFolder& folder, const std::string& log) {
  write_file(folder.file("log"), log);
  EXPECT_THROW(KvStore(folder.path()), DamagedLogError);
  EXPECT_EQ(read_file(folder.file("log")), log);
}

}  // namespace

TEST(Recovery, ChangedByteInTheMiddleIsAnError) {
  TempFolder folder;
  const Record middle{RecordType::Put, "middle", "some value"};
  const std::string before = encode({RecordType::Put, "first", "1"});
  const std::string after = encode({RecordType::Put, "last", "3"});

  // Damage each byte of the checksum, type, key and value. The two sizes, at
  // bytes 5 to 12, are a separate case.
  const std::size_t record_size = encode(middle).size();
  for (std::size_t i = 0; i < record_size; ++i) {
    if (i >= 5 && i < kHeaderSize) continue;
    SCOPED_TRACE("byte " + std::to_string(i));
    std::string damaged = encode(middle);
    damaged[i] ^= 0x20;
    expect_damaged(folder, before + damaged + after);
  }
}

TEST(Recovery, UnknownRecordTypeIsAnError) {
  TempFolder folder;
  expect_damaged(folder, encode({static_cast<RecordType>(3), "key", "value"}));
}
