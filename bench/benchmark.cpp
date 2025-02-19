// Measures writes per second in each sync mode, and the time to recover one
// million records.
//
// Usage: benchmark [folder]   (default: bench-data in the current folder)
//
// The folder must be on a real drive. On a RAM disk, syncing does nothing.

#include <fcntl.h>
#include <linux/magic.h>
#include <sys/vfs.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include "kv_store.h"

namespace {

constexpr int kRuns = 5;
constexpr std::uint32_t kSyncEvery = 100;
constexpr int kDistinctKeys = 10'000;
constexpr int kRecoveryRecords = 1'000'000;

double seconds_since(std::chrono::steady_clock::time_point start) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

std::string key_for(int number) {
  char key[16];
  std::snprintf(key, sizeof key, "key%09d", number);
  return key;
}

struct Summary {
  double median, lowest, highest;
};

Summary summarize(std::vector<double> results) {
  std::sort(results.begin(), results.end());
  return {results[results.size() / 2], results.front(), results.back()};
}

// Returns writes per second. Each run starts with an empty database.
double measure_writes(const std::string& folder, SyncMode mode, std::size_t value_size,
                      int writes) {
  std::filesystem::remove_all(folder);
  const std::string value(value_size, 'v');
  KvStore store(folder, mode, kSyncEvery);
  const auto start = std::chrono::steady_clock::now();
  for (int i = 0; i < writes; ++i) store.put(key_for(i % kDistinctKeys), value);
  return writes / seconds_since(start);
}

void benchmark_writes(const std::string& folder) {
  struct Case {
    const char* name;
    SyncMode mode;
    std::size_t value_size;
    int writes;  // more for the faster modes, so that each run takes long enough
  };
  const std::vector<Case> cases = {
      {"Always", SyncMode::Always, 100, 2'000},
      {"EveryN (100)", SyncMode::EveryN, 100, 100'000},
      {"Never", SyncMode::Never, 100, 1'000'000},
      {"Always", SyncMode::Always, 10'240, 2'000},
      {"EveryN (100)", SyncMode::EveryN, 10'240, 20'000},
      {"Never", SyncMode::Never, 10'240, 50'000},
  };
  std::printf("%-14s %11s %9s %12s   (lowest - highest of %d runs)\n", "mode",
              "value bytes", "writes", "writes/s", kRuns);
  for (const Case& c : cases) {
    std::vector<double> results;
    for (int run = 0; run < kRuns; ++run) {
      results.push_back(measure_writes(folder, c.mode, c.value_size, c.writes));
    }
    const Summary s = summarize(results);
    std::printf("%-14s %11zu %9d %12.0f   (%.0f - %.0f)\n", c.name, c.value_size,
                c.writes, s.median, s.lowest, s.highest);
    std::fflush(stdout);
  }
}

// Asks the system to forget its in-memory copy of the log, so that recovery has
// to read the drive. Works only for data that is already on the drive.
void drop_from_page_cache(const std::string& path) {
  const UniqueFd fd(::open(path.c_str(), O_RDONLY));
  if (fd.get() < 0 || ::fsync(fd.get()) != 0 ||
      ::posix_fadvise(fd.get(), 0, 0, POSIX_FADV_DONTNEED) != 0) {
    throw std::runtime_error("cannot drop " + path + " from the page cache");
  }
}

void benchmark_recovery(const std::string& folder) {
  std::filesystem::remove_all(folder);
  {
    KvStore store(folder, SyncMode::Never);
    const std::string value(100, 'v');
    for (int i = 0; i < kRecoveryRecords; ++i) store.put(key_for(i), value);
  }
  const std::string log = folder + "/log";
  std::printf("\nrecovery of %d records with 100-byte values, %.0f MB log\n",
              kRecoveryRecords, static_cast<double>(std::filesystem::file_size(log)) / 1e6);
  for (const bool cached : {false, true}) {
    std::vector<double> results;
    for (int run = 0; run < kRuns; ++run) {
      if (!cached) drop_from_page_cache(log);
      const auto start = std::chrono::steady_clock::now();
      const KvStore store(folder, SyncMode::Never);
      results.push_back(seconds_since(start));
      if (store.size() != kRecoveryRecords) throw std::runtime_error("records are missing");
    }
    const Summary s = summarize(results);
    std::printf("%-26s %.2f s   (%.2f - %.2f)\n",
                cached ? "log in the page cache" : "log read from the drive", s.median,
                s.lowest, s.highest);
  }
}

}  // namespace

int main(int argc, char** argv) {
#ifndef __OPTIMIZE__
  std::fprintf(stderr, "build with -DCMAKE_BUILD_TYPE=Release first\n");
  return 1;
#endif
  try {
    const std::string base = argc > 1 ? argv[1] : "bench-data";
    std::filesystem::create_directories(base);
    struct statfs info {};
    if (::statfs(base.c_str(), &info) != 0) throw std::runtime_error("statfs failed");
    if (info.f_type == TMPFS_MAGIC || info.f_type == RAMFS_MAGIC) {
      throw std::runtime_error(base + " is on a RAM disk; choose a folder on a real drive");
    }
    std::printf("g++ %s, filesystem type 0x%lx%s\n\n", __VERSION__,
                static_cast<unsigned long>(info.f_type),
                info.f_type == EXT4_SUPER_MAGIC ? " (ext4)" : "");

    const std::string folder = base + "/db";
    benchmark_writes(folder);
    benchmark_recovery(folder);
    std::filesystem::remove_all(folder);
  } catch (const std::exception& error) {
    std::fprintf(stderr, "benchmark: %s\n", error.what());
    return 1;
  }
}
