#include <sys/wait.h>
#include <unistd.h>

#include "kv_store.h"
#include "test_util.h"

TEST(Lock, SecondProcessIsRefused) {
  TempFolder folder;
  KvStore store(folder.path());
  const pid_t child = ::fork();
  ASSERT_GE(child, 0);
  if (child == 0) {
    // _exit() skips destructors and GoogleTest's own reporting in the child.
    try {
      KvStore second(folder.path());
      ::_exit(1);
    } catch (const std::runtime_error&) {
      ::_exit(0);
    }
  }
  int status = 0;
  ASSERT_EQ(::waitpid(child, &status, 0), child);
  EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

TEST(Lock, RefusedOpeningLeavesTheLogAlone) {
  TempFolder folder;
  KvStore store(folder.path());
  store.put("a", "1");
  // Looks like a cut-off write, which opening would normally remove. It could
  // also be a write that the first process is in the middle of.
  const std::string log = read_file(folder.file("log")) + "half";
  write_file(folder.file("log"), log);
  EXPECT_THROW(KvStore(folder.path()), std::runtime_error);
  EXPECT_EQ(read_file(folder.file("log")), log);
}

TEST(Lock, ReleasedWhenTheStoreCloses) {
  TempFolder folder;
  { KvStore store(folder.path()); }
  EXPECT_NO_THROW(KvStore(folder.path()));
}

TEST(Lock, ReleasedWhenOpeningFails) {
  TempFolder folder;
  std::string log;
  encode_record(log, static_cast<RecordType>(9), "unknown", "type");
  write_file(folder.file("log"), log);
  EXPECT_THROW(KvStore(folder.path()), DamagedLogError);
  write_file(folder.file("log"), "");
  EXPECT_NO_THROW(KvStore(folder.path()));
}
