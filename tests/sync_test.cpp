#include "fault_injection.h"
#include "kv_store.h"
#include "test_util.h"

using Calls = std::vector<std::string>;

// These tests check that fsync() is called at the right time. Whether the drive
// then keeps its promise can only be tested by cutting the power.

TEST(Sync, AlwaysSyncsAfterEveryWrite) {
  TempFolder folder;
  KvStore store(folder.path(), SyncMode::Always);
  FaultInjection faults;
  store.put("a", "1");
  EXPECT_EQ(faults.calls, (Calls{"write log", "fsync log"}));
  store.del("a");
  EXPECT_EQ(faults.calls, (Calls{"write log", "fsync log", "write log", "fsync log"}));
}

TEST(Sync, EveryNSyncsAfterNWrites) {
  TempFolder folder;
  KvStore store(folder.path(), SyncMode::EveryN, 3);
  FaultInjection faults;
  const Calls three_writes{"write log", "write log", "write log", "fsync log"};
  for (int round = 0; round < 2; ++round) {
    faults.calls.clear();
    store.put("a", "1");
    store.put("b", "1");
    store.del("a");
    EXPECT_EQ(faults.calls, three_writes);
  }
}

TEST(Sync, EveryNSyncsTheRestWhenClosing) {
  TempFolder folder;
  FaultInjection faults;
  {
    KvStore store(folder.path(), SyncMode::EveryN, 3);
    store.put("a", "1");
    faults.calls.clear();
  }
  EXPECT_EQ(faults.calls, Calls{"fsync log"});
}

TEST(Sync, NeverDoesNotSyncWrites) {
  TempFolder folder;
  FaultInjection faults;
  {
    KvStore store(folder.path(), SyncMode::Never);
    faults.calls.clear();
    store.put("a", "1");
    store.put("b", "1");
  }
  EXPECT_EQ(faults.calls, (Calls{"write log", "write log"}));
}

TEST(Sync, SyncEveryZeroWritesIsRejected) {
  TempFolder folder;
  EXPECT_THROW(KvStore(folder.path(), SyncMode::EveryN, 0), std::invalid_argument);
}

TEST(Sync, WritesAreRefusedAfterAFailedSync) {
  TempFolder folder;
  KvStore store(folder.path(), SyncMode::Always);
  store.put("key", "old");
  FaultInjection faults;
  faults.fail_on = "fsync log";
  EXPECT_THROW(store.put("key", "new"), std::system_error);
  EXPECT_EQ(store.get("key"), "old");

  // The drive works again, but the store must not trust it.
  faults.fail_on.clear();
  faults.calls.clear();
  EXPECT_THROW(store.put("key", "newer"), WritesRefusedError);
  EXPECT_THROW(store.del("key"), WritesRefusedError);
  EXPECT_EQ(store.get("key"), "old");
  EXPECT_EQ(faults.calls, Calls{});
}

TEST(Sync, OpeningSyncsTheLogAndItsFolderInEveryMode) {
  for (const SyncMode mode : {SyncMode::Always, SyncMode::EveryN, SyncMode::Never}) {
    TempFolder folder;
    for (int opening = 0; opening < 2; ++opening) {
      FaultInjection faults;
      KvStore store(folder.path(), mode);
      EXPECT_EQ(faults.calls, (Calls{"fsync log", "fsync folder"}));
    }
  }
}

TEST(Sync, NewDatabaseFolderIsSyncedInItsParent) {
  TempFolder folder;
  FaultInjection faults;
  KvStore store(folder.file("db"));
  EXPECT_EQ(faults.calls, (Calls{"fsync folder", "fsync log", "fsync folder"}));
}

TEST(Sync, OpeningFailsIfTheFolderCannotBeSynced) {
  TempFolder folder;
  FaultInjection faults;
  faults.fail_on = "fsync folder";
  EXPECT_THROW(KvStore(folder.path()), std::system_error);
}
