#include <sys/resource.h>

#include <csignal>

#include "fault_injection.h"
#include "kv_store.h"
#include "test_util.h"

namespace {

// Limits the size of files this process can write. A write that crosses the
// limit is stored up to the limit and the next one fails, like on a full disk.
class FileSizeLimit {
 public:
  explicit FileSizeLimit(std::uint64_t bytes) {
    // By default, crossing the limit also kills the process with this signal.
    old_handler_ = std::signal(SIGXFSZ, SIG_IGN);
    ::getrlimit(RLIMIT_FSIZE, &old_limit_);
    rlimit limit = old_limit_;
    limit.rlim_cur = bytes;
    if (::setrlimit(RLIMIT_FSIZE, &limit) != 0) throw std::runtime_error("setrlimit");
  }
  ~FileSizeLimit() {
    ::setrlimit(RLIMIT_FSIZE, &old_limit_);
    std::signal(SIGXFSZ, old_handler_);
  }
  FileSizeLimit(const FileSizeLimit&) = delete;
  FileSizeLimit& operator=(const FileSizeLimit&) = delete;

 private:
  rlimit old_limit_{};
  void (*old_handler_)(int) = SIG_DFL;
};

}  // namespace

TEST(Failure, ShortWritesAreContinued) {
  TempFolder folder;
  {
    FaultInjection faults;
    faults.largest_write = 7;
    KvStore(folder.path()).put("key", "a value longer than seven bytes");
    EXPECT_GT(faults.calls.size(), 1u);
  }
  EXPECT_EQ(KvStore(folder.path()).get("key"), "a value longer than seven bytes");
}

// Runs out of space after each possible number of bytes of the failing record.
TEST(Failure, FullDiskLeavesNoPartOfTheRecordBehind) {
  const std::size_t record_size = kHeaderSize + std::string_view("keynew").size();
  for (std::size_t stored = 0; stored < record_size; ++stored) {
    SCOPED_TRACE("full after " + std::to_string(stored) + " bytes");
    TempFolder folder;
    {
      KvStore store(folder.path());
      store.put("key", "old");
      const std::string before = read_file(folder.file("log"));
      {
        FileSizeLimit limit(before.size() + stored);
        EXPECT_THROW(store.put("key", "new"), std::system_error);
      }
      EXPECT_EQ(store.get("key"), "old");
      EXPECT_EQ(read_file(folder.file("log")), before);

      // Once there is space again, the store goes on as if nothing happened.
      store.put("later", "x");
    }
    KvStore reopened(folder.path());
    EXPECT_EQ(reopened.discarded_bytes(), 0u);
    EXPECT_EQ(reopened.get("key"), "old");
    EXPECT_EQ(reopened.get("later"), "x");
  }
}

TEST(Failure, FailedDeleteKeepsTheKey) {
  TempFolder folder;
  KvStore store(folder.path());
  store.put("key", "value");
  {
    FileSizeLimit limit(std::filesystem::file_size(folder.file("log")) + 5);
    EXPECT_THROW(store.del("key"), std::system_error);
  }
  EXPECT_EQ(store.get("key"), "value");
  EXPECT_TRUE(store.del("key"));
}

// If the partial record can't be removed, a later write would land after it.
TEST(Failure, WritesAreRefusedIfThePartialRecordCannotBeRemoved) {
  TempFolder folder;
  {
    KvStore store(folder.path());
    store.put("key", "old");
    const std::uint64_t size = std::filesystem::file_size(folder.file("log"));
    {
      FaultInjection faults;
      faults.fail_on = "ftruncate log";
      FileSizeLimit limit(size + 5);
      EXPECT_THROW(store.put("key", "new"), std::system_error);
    }
    EXPECT_EQ(std::filesystem::file_size(folder.file("log")), size + 5);

    EXPECT_THROW(store.put("key", "newer"), WritesRefusedError);
    EXPECT_THROW(store.del("key"), WritesRefusedError);
    EXPECT_EQ(store.get("key"), "old");
    EXPECT_EQ(std::filesystem::file_size(folder.file("log")), size + 5);
  }
  // Now it's a half-finished last write like any other.
  KvStore reopened(folder.path());
  EXPECT_EQ(reopened.discarded_bytes(), 5u);
  EXPECT_EQ(reopened.get("key"), "old");
  reopened.put("key", "new");
  EXPECT_EQ(reopened.get("key"), "new");
}
