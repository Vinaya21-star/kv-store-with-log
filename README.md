# Key-value store with a log

A small C++20 database that keeps all data in memory and writes every change to
a log file first. On startup it replays the log to rebuild the data.

## Build and test

```bash
cmake -B build -DASAN=ON && cmake --build build && ctest --test-dir build --output-on-failure
```

## Run

```bash
build/kv mydata put name "Ada Lovelace"   # creates the folder mydata if needed
build/kv mydata get name
build/kv mydata del name
build/kv mydata compact
```

The exit status is 0 for success, 1 if the key doesn't exist and 2 for an error.
