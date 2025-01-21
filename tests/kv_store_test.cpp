#include "kv_store.h"

#include "test_util.h"

using namespace std::string_literals;

TEST(KvStore, PutGetDelete) {
  TempFolder folder;
  KvStore store(folder.path());
  EXPECT_EQ(store.get("a"), std::nullopt);
  store.put("a", "1");
  EXPECT_EQ(store.get("a"), "1");
  store.put("a", "2");
  EXPECT_EQ(store.get("a"), "2");
  EXPECT_EQ(store.size(), 1u);
  EXPECT_TRUE(store.del("a"));
  EXPECT_EQ(store.get("a"), std::nullopt);
  EXPECT_EQ(store.size(), 0u);
}

TEST(KvStore, DataSurvivesReopening) {
  TempFolder folder;
  const std::string odd_key = "\0\n\xff"s;
  const std::string odd_value = "\xff\0\0"s;
  {
    KvStore store(folder.path());
    store.put("kept", "old");
    store.put("kept", "new");
    store.put("deleted", "x");
    store.put(odd_key, odd_value);
    store.del("deleted");
  }
  for (int i = 0; i < 2; ++i) {
    KvStore store(folder.path());
    EXPECT_EQ(store.size(), 2u);
    EXPECT_EQ(store.get("kept"), "new");
    EXPECT_EQ(store.get("deleted"), std::nullopt);
    EXPECT_EQ(store.get(odd_key), odd_value);
  }
}

TEST(KvStore, MissingFolderIsCreated) {
  TempFolder folder;
  KvStore(folder.file("db")).put("a", "1");
  EXPECT_EQ(KvStore(folder.file("db")).get("a"), "1");
}

TEST(KvStore, UnusableFolderIsReported) {
  TempFolder folder;
  EXPECT_THROW(KvStore(folder.file("missing/db")), std::system_error);
  write_file(folder.file("plain-file"), "");
  EXPECT_THROW(KvStore(folder.file("plain-file")), std::system_error);
}

TEST(KvStore, EmptyLogIsAnEmptyStore) {
  TempFolder folder;
  write_file(folder.file("log"), "");
  EXPECT_EQ(KvStore(folder.path()).size(), 0u);
}

TEST(KvStore, DeletingAMissingKeyWritesNothing) {
  TempFolder folder;
  KvStore store(folder.path());
  store.put("a", "1");
  const std::string before = read_file(folder.file("log"));
  EXPECT_FALSE(store.del("b"));
  EXPECT_EQ(read_file(folder.file("log")), before);
}

TEST(KvStore, EmptyValueIsNotAMissingKey) {
  TempFolder folder;
  KvStore(folder.path()).put("empty", "");
  KvStore store(folder.path());
  EXPECT_EQ(store.get("empty"), "");
  EXPECT_EQ(store.get("missing"), std::nullopt);
}

TEST(KvStore, SizeLimits) {
  TempFolder folder;
  const std::string largest_key(kMaxKeySize, 'k');
  const std::string largest_value(kMaxValueSize, 'v');
  {
    KvStore store(folder.path());
    EXPECT_THROW(store.put("", "v"), std::invalid_argument);
    EXPECT_THROW(store.put(largest_key + "k", "v"), std::invalid_argument);
    EXPECT_THROW(store.put("k", largest_value + "v"), std::invalid_argument);
    EXPECT_EQ(read_file(folder.file("log")), "");
    store.put(largest_key, largest_value);
  }
  EXPECT_EQ(KvStore(folder.path()).get(largest_key), largest_value);
}
