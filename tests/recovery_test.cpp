#include <map>
#include <vector>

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

using Data = std::map<std::string, std::string>;

void apply_record(Data& data, const Record& record) {
  if (record.type == RecordType::Put) {
    data[record.key] = record.value;
  } else {
    data.erase(record.key);
  }
}

void expect_contents(const KvStore& store, const Data& expected) {
  EXPECT_EQ(store.size(), expected.size());
  for (const auto& [key, value] : expected) EXPECT_EQ(store.get(key), value);
}

// Opening must fail and must not touch the file.
void expect_damaged(const TempFolder& folder, const std::string& log) {
  write_file(folder.file("log"), log);
  EXPECT_THROW(KvStore(folder.path()), DamagedLogError);
  EXPECT_EQ(read_file(folder.file("log")), log);
}

// The log must open with only `kept` left in it, and must still accept writes.
void expect_cut_back(const TempFolder& folder, const std::string& log,
                     const std::string& kept) {
  write_file(folder.file("log"), log);
  {
    KvStore store(folder.path());
    EXPECT_EQ(store.discarded_bytes(), log.size() - kept.size());
    EXPECT_EQ(read_file(folder.file("log")), kept);
    store.put("written after recovery", "x");
  }
  KvStore reopened(folder.path());
  EXPECT_EQ(reopened.discarded_bytes(), 0u);
  EXPECT_EQ(reopened.get("written after recovery"), "x");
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

// Cuts a log of 20 records at every possible length.
TEST(Recovery, LogCutAtEveryByteKeepsExactlyTheCompleteRecords) {
  std::vector<Record> records;
  for (int i = 0; i < 20; ++i) {
    // Seven names, so some records overwrite or delete earlier ones.
    const auto key = [](int n) { return "key" + std::to_string(n % 7); };
    if (i % 5 == 4) {
      records.push_back({RecordType::Delete, key(i - 2), ""});
    } else {
      const std::string value(i * 2, static_cast<char>(i));
      records.push_back({RecordType::Put, key(i), value});
    }
  }

  // Written by the store itself, so this also tests that it writes this format.
  TempFolder source;
  std::string expected_log;
  {
    KvStore store(source.path());
    for (const Record& record : records) {
      if (record.type == RecordType::Put) {
        store.put(record.key, record.value);
      } else {
        ASSERT_TRUE(store.del(record.key));
      }
      expected_log += encode(record);
    }
  }
  const std::string log = read_file(source.file("log"));
  ASSERT_EQ(log, expected_log);

  TempFolder folder;
  Data expected;
  std::size_t complete = 0;       // number of records that fit
  std::size_t complete_size = 0;  // and their total size
  for (std::size_t length = 0; length <= log.size(); ++length) {
    SCOPED_TRACE("cut to " + std::to_string(length) + " bytes");
    if (complete < records.size() &&
        length == complete_size + encode(records[complete]).size()) {
      apply_record(expected, records[complete]);
      complete_size = length;
      ++complete;
    }
    write_file(folder.file("log"), log.substr(0, length));
    expect_contents(KvStore(folder.path()), expected);
    expect_cut_back(folder, log.substr(0, length), log.substr(0, complete_size));
    if (HasFailure()) return;  // one report is enough
  }
  EXPECT_EQ(complete, records.size());
}

TEST(Recovery, BadChecksumOnTheLastRecordIsCutOff) {
  TempFolder folder;
  const std::string first = encode({RecordType::Put, "first", "1"});
  const std::string last = encode({RecordType::Put, "last", "value"});
  for (std::size_t i = 0; i < last.size(); ++i) {
    if (i >= 5 && i < kHeaderSize) continue;  // the sizes are tested below
    SCOPED_TRACE("byte " + std::to_string(i));
    std::string damaged = last;
    damaged[i] ^= 0x20;
    expect_cut_back(folder, first + damaged, first);
  }
}

TEST(Recovery, DamageInTheOnlyRecordIsCutOff) {
  TempFolder folder;
  std::string damaged = encode({RecordType::Put, "only", "value"});
  damaged.back() ^= 1;
  expect_cut_back(folder, damaged, "");
}

// The sizes claim 4 GB each. If they were trusted, this would run out of memory.
TEST(Recovery, HugeSizesAreNotAllocated) {
  TempFolder folder;
  const std::string first = encode({RecordType::Put, "first", "1"});
  std::string damaged = encode({RecordType::Put, "last", "value"});
  damaged.replace(5, 8, "\xff\xff\xff\xff\xff\xff\xff\xff");
  expect_cut_back(folder, first + damaged, first);
}

// Sizes over the limits, inside a file that is long enough to hold them.
TEST(Recovery, SizeOverTheLimitCountsAsABadChecksum) {
  TempFolder folder;
  const std::string first = encode({RecordType::Put, "first", "1"});
  const std::string oversized =
      encode({RecordType::Put, std::string(kMaxKeySize + 1, 'k'), "value"});
  expect_cut_back(folder, first + oversized, first);
  expect_damaged(folder, oversized + first);
}

// The known limit of this format: a damaged size that points past the end of the
// file can't be told apart from a cut-off write, so the good record after it is
// lost. A separate checksum for the header would fix this.
TEST(Recovery, KnownLimitDamagedSizeInTheMiddleLooksCutOff) {
  TempFolder folder;
  const std::string first = encode({RecordType::Put, "first", "1"});
  std::string damaged = encode({RecordType::Put, "middle", "2"});
  damaged[10] ^= 0x20;  // adds 8192 to the value size
  const std::string last = encode({RecordType::Put, "last", "3"});
  expect_cut_back(folder, first + damaged + last, first);
}

// A damaged size that stays inside the file is caught by the checksum.
TEST(Recovery, DamagedSizeInsideTheFileIsAnError) {
  TempFolder folder;
  std::string damaged = encode({RecordType::Put, "middle", "2"});
  damaged[9] = 2;  // the value size was 1
  expect_damaged(folder, damaged + encode({RecordType::Put, "last", "3"}));
}
