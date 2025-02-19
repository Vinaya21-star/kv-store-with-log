# Key-value store with a log

A small C++20 database that keeps all data in memory and writes every change to
a checksummed log file first. On startup it replays the log to rebuild the data,
including after a crash in the middle of a write or a compaction.

## Build, test and run

Needs Linux, CMake 3.20, git and a C++20 compiler (tested with g++ 16.2.1). The first
configure downloads GoogleTest.

```bash
cmake -B build -DASAN=ON && cmake --build build && ctest --test-dir build --output-on-failure

build/kv mydata put name "Ada Lovelace"   # creates the folder mydata if needed
build/kv mydata get name
build/kv mydata del name
build/kv mydata compact
```

`kv` exits with 0 for success, 1 if the key doesn't exist and 2 for an error.

## What is guaranteed after `put` returns

| Mode | This process dies (even `SIGKILL`) | Power cut or system crash |
|---|---|---|
| `Always` | kept | kept, if the drive honours `fsync` |
| `EveryN` | kept | up to the last N - 1 writes may be lost (N is 100 by default) |
| `Never` | kept | any write since the store was opened or last compacted may be lost |

The same holds for `del`. See the second known limit for power cuts in the last two
modes. Opening and compacting sync in every mode. The command
line always uses `Always`. If `put` throws, the data in memory is unchanged. If it
was the sync that failed, the change may still be there after reopening.

## Design

- **Write order:** append to the log, sync if the mode says so, then update the
  `std::unordered_map`. Memory never holds a change that the log doesn't.
- **Record:** CRC-32 (4 bytes), type (1), key size (4), value size (4), key, value.
  Fields are written byte by byte in little-endian order, so there is no padding.
- **Recovery:** a record that runs past the end of the file, or a last record with
  a bad checksum, is a write that was cut off, so it is removed. A bad checksum
  with more data after it is real damage: opening fails and the file isn't touched.
- **Compaction:** write `log.tmp`, sync it, rename it to `log`, sync the folder. The
  rename replaces the log in one step, so a crash leaves one complete log.
- **Failures:** a partly written record (full disk) is cut off again, and the store
  goes on. If that fails, or any `fsync` fails, further writes are refused.
- **Lock:** `flock` on a separate file, taken before anything else is touched.
  Compaction replaces the log, and a lock on the old file would protect nothing.

## Tests

The log is cut at every byte, damaged byte by byte and filled up at every byte of a
record; a writing process is killed 30 times, about half of them during compaction;
100,000 random operations are compared with a `std::map`.

**The kill test doesn't prove that syncing works.** After a process dies, the
operating system still holds its unsynced data and stores it later, so the test
passes even in `Never` mode. Only a power cut or a simulated disk would reveal a
missing `fsync`, and neither was tried. Other tests do check that `fsync` is
*called* at the right points and what happens when it fails.

## Results

Median of 5 runs, with the lowest and highest in brackets.

| Writes per second | 100-byte values | 10 KB values |
|---|---|---|
| `Always` | 152 (147 - 154) | 152 (151 - 153) |
| `EveryN`, N = 100 | 15,088 (15,010 - 15,323) | 10,543 (9,403 - 10,599) |
| `Never` | 1,336,865 (1,310,961 - 1,371,597) | 38,221 (37,511 - 38,617) |

Recovering 1 million records with 100-byte values (a 125 MB log) took 0.69 s
(0.68 - 0.71) read from the drive and 0.68 s (0.66 - 0.75) from the page cache.

- In `Always`, one sync takes about 6.6 ms, so the value size makes no difference.
- In `Never` with 10 KB values, a write takes 26 microseconds, and nearly all of that
  is the checksum: the simple table version took 25 - 28 on its own (about 400 MB/s).

Intel Core i7-14700HX (mixed performance and efficiency cores), Samsung MZVL21T0HCLR
NVMe SSD, ext4, Linux 7.3.8, g++ 16.2.1, Release build (`-O3 -DNDEBUG`), with a
desktop session running. To repeat it, in a folder that isn't on a RAM disk:

```bash
cmake -B build-release -DCMAKE_BUILD_TYPE=Release && cmake --build build-release
build-release/benchmark
```

## Known limits

- **A damaged size field in the middle of the log can look like a cut-off write.** If
  the size points past the end of the file, that record *and every good record after
  it* are removed. The `kv` command prints how many bytes it removed. Giving the
  header its own checksum would fix this.
- After a power cut in `EveryN` or `Never` mode, the drive may have stored a later
  unsynced record but not an earlier one. That counts as damage, so opening fails.
- After a failed `fsync`, reopening reads what the system still has in memory, which
  may not be on the drive. Compacting after reopening writes everything again.
- The log only shrinks when `compact` is called. All data must fit in memory.
- One process and one thread at a time. Only built and tested on Linux; the macOS
  sync call (`F_FULLFSYNC`) is in the code but was never run.
