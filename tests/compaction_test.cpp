#include "fault_injection.h"
#include "kv_store.h"
#include "test_util.h"

using Calls = std::vector<std::string>;

namespace {

// Two live keys, plus outdated records for compaction to remove.
void fill(KvStore& store) {
  store.put("a", "old");
  store.put("a", "1");
  store.put("deleted", "x");
  store.del("deleted");
  store.put("b", "");
}

void expect_filled(const KvStore& store) {
  EXPECT_EQ(store.size(), 2u);
  EXPECT_EQ(store.get("a"), "1");
  EXPECT_EQ(store.get("b"), "");
}

}  // namespace

TEST(Compaction, KeepsOnlyCurrentData) {
  TempFolder folder;
  {
    KvStore store(folder.path());
    fill(store);
    store.compact();
    expect_filled(store);
    EXPECT_EQ(std::filesystem::file_size(folder.file("log")),
              2 * kHeaderSize + std::string_view("a1b").size());
    EXPECT_FALSE(std::filesystem::exists(folder.file("log.tmp")));

    store.put("after", "2");  // must go to the new file
  }
  KvStore reopened(folder.path());
  EXPECT_EQ(reopened.get("after"), "2");
  EXPECT_TRUE(reopened.del("after"));
  expect_filled(reopened);
}

TEST(Compaction, EmptyStoreGivesAnEmptyLog) {
  TempFolder folder;
  KvStore store(folder.path());
  store.put("a", "1");
  store.del("a");
  store.compact();
  EXPECT_EQ(read_file(folder.file("log")), "");
}

TEST(Compaction, MoreDataThanOneBuffer) {
  TempFolder folder;
  const std::string value(400'000, 'v');
  {
    KvStore store(folder.path(), SyncMode::Never);
    for (int i = 0; i < 10; ++i) store.put(std::to_string(i), value);
    store.compact();
  }
  KvStore reopened(folder.path());
  EXPECT_EQ(reopened.size(), 10u);
  for (int i = 0; i < 10; ++i) EXPECT_EQ(reopened.get(std::to_string(i)), value);
}

// The order matters: contents first, then the name, then the folder.
TEST(Compaction, SyncsInTheRightOrderInEveryMode) {
  for (const SyncMode mode : {SyncMode::Always, SyncMode::EveryN, SyncMode::Never}) {
    TempFolder folder;
    KvStore store(folder.path(), mode);
    fill(store);
    FaultInjection faults;
    store.compact();
    EXPECT_EQ(faults.calls, (Calls{"write log.tmp", "fsync log.tmp", "rename log.tmp",
                                   "fsync folder"}));
  }
}

TEST(Compaction, LeftoverFileIsDeletedWhenOpening) {
  TempFolder folder;
  {
    KvStore store(folder.path());
    fill(store);
  }
  write_file(folder.file("log.tmp"), "half of a compacted log");
  KvStore store(folder.path());
  EXPECT_FALSE(std::filesystem::exists(folder.file("log.tmp")));
  expect_filled(store);
}

TEST(Compaction, SecondProcessDoesNotDeleteTheNewLog) {
  TempFolder folder;
  KvStore store(folder.path());
  write_file(folder.file("log.tmp"), "the first process is compacting");
  EXPECT_THROW(KvStore(folder.path()), std::runtime_error);
  EXPECT_TRUE(std::filesystem::exists(folder.file("log.tmp")));
}

// Before the rename, a failure changes nothing and the store stays usable.
TEST(Compaction, FullDiskLeavesTheStoreUsable) {
  TempFolder folder;
  {
    KvStore store(folder.path());
    fill(store);
    const std::string log = read_file(folder.file("log"));
    {
      FileSizeLimit limit(20);
      EXPECT_THROW(store.compact(), std::system_error);
    }
    EXPECT_EQ(read_file(folder.file("log")), log);
    EXPECT_FALSE(std::filesystem::exists(folder.file("log.tmp")));
    store.put("after", "2");
  }
  KvStore reopened(folder.path());
  EXPECT_EQ(reopened.get("after"), "2");
  EXPECT_TRUE(reopened.del("after"));
  expect_filled(reopened);
}

// A failed write is undone by cutting the log back to its last known size, which
// compaction changes.
TEST(Compaction, FailedWriteAfterwardsIsUndone) {
  TempFolder folder;
  KvStore store(folder.path());
  fill(store);
  store.compact();
  const std::string log = read_file(folder.file("log"));
  {
    FileSizeLimit limit(log.size() + 5);
    EXPECT_THROW(store.put("a", "2"), std::system_error);
  }
  EXPECT_EQ(read_file(folder.file("log")), log);
}

TEST(Compaction, FailedRenameLeavesTheStoreUsable) {
  TempFolder folder;
  {
    KvStore store(folder.path());
    fill(store);
    FaultInjection faults;
    faults.fail_on = "rename log.tmp";
    EXPECT_THROW(store.compact(), std::system_error);
    EXPECT_FALSE(std::filesystem::exists(folder.file("log.tmp")));
    store.put("after", "2");
  }
  EXPECT_EQ(KvStore(folder.path()).get("after"), "2");
}

// A failed sync always means no more writes, whichever file it was for.
TEST(Compaction, FailedSyncRefusesWritesButLosesNothing) {
  for (const std::string call : {"fsync log.tmp", "fsync folder"}) {
    SCOPED_TRACE(call);
    TempFolder folder;
    {
      KvStore store(folder.path());
      fill(store);
      FaultInjection faults;
      faults.fail_on = call;
      EXPECT_THROW(store.compact(), std::system_error);
      faults.fail_on.clear();
      EXPECT_THROW(store.put("after", "2"), WritesRefusedError);
      EXPECT_THROW(store.compact(), WritesRefusedError);
      expect_filled(store);
    }
    KvStore reopened(folder.path());
    expect_filled(reopened);
    reopened.put("after", "2");
  }
}
