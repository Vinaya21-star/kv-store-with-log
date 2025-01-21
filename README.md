# Key-value store with a log

A small C++20 database that keeps all data in memory and writes every change to
a log file first. On startup it replays the log to rebuild the data.

## Build and test

```bash
cmake -B build -DASAN=ON && cmake --build build && ctest --test-dir build --output-on-failure
```
