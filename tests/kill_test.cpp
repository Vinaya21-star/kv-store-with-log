#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <random>

#include "kv_store.h"
#include "test_util.h"

namespace {

std::string value_for(int number) { return "value " + std::to_string(number * 7); }

// Writes numbered keys until it is killed. Prints each number only after put()
// has returned, because that is when the store has promised to keep it.
[[noreturn]] void write_until_killed(const std::string& folder, SyncMode mode, int out) {
  try {
    KvStore store(folder, mode);
    for (int number = 0;; ++number) {
      store.put(std::to_string(number), value_for(number));
      const std::string line = std::to_string(number) + "\n";
      if (::write(out, line.data(), line.size()) < 0) break;
      if (number % 500 == 499) store.compact();  // so that some kills land in here
    }
  } catch (const std::exception&) {
  }
  ::_exit(1);
}

}  // namespace

// This shows that recovery works, not that syncing does: after a process dies,
// the operating system still holds its unsynced data and stores it later. The
// test would pass without a single fsync(), and it does pass in Never mode.
TEST(Kill, EveryPrintedKeySurvivesSigkill) {
  std::mt19937 random(12345);  // fixed, although the timing still varies
  for (int round = 0; round < 30; ++round) {
    SCOPED_TRACE("round " + std::to_string(round));
    const SyncMode mode = static_cast<SyncMode>(round % 3);
    const int lines_wanted = std::uniform_int_distribution<int>(1, 2000)(random);
    TempFolder folder;

    int pipe_ends[2];
    ASSERT_EQ(::pipe(pipe_ends), 0);
    const pid_t child = ::fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
      ::close(pipe_ends[0]);
      write_until_killed(folder.path(), mode, pipe_ends[1]);
    }
    ::close(pipe_ends[1]);

    // Kill the child after enough lines, then read what it printed until then.
    int printed = 0;
    bool killed = false;
    char buffer[4096];
    ssize_t count;
    while ((count = ::read(pipe_ends[0], buffer, sizeof buffer)) > 0) {
      printed += static_cast<int>(std::count(buffer, buffer + count, '\n'));
      if (!killed && printed >= lines_wanted) {
        // Without a delay, the kill would nearly always land just after a print.
        ::usleep(static_cast<useconds_t>(random() % 2000));
        ::kill(child, SIGKILL);
        killed = true;
      }
    }
    ::close(pipe_ends[0]);
    int status = 0;
    ASSERT_EQ(::waitpid(child, &status, 0), child);
    ASSERT_TRUE(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);

    const KvStore store(folder.path());
    for (int number = 0; number < printed; ++number) {
      ASSERT_EQ(store.get(std::to_string(number)), value_for(number));
    }
    // One more key may be there: written, but killed before it was printed.
    const int size = static_cast<int>(store.size());
    EXPECT_TRUE(size == printed || size == printed + 1) << size << " and " << printed;
    if (size > printed) {
      EXPECT_EQ(store.get(std::to_string(printed)), value_for(printed));
    }
  }
}
