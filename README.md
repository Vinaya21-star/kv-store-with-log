# Key-Value Store with a Log

A small C++ store for learning how an append-only log can rebuild in-memory data after a restart.

## Run it

Use a C++20 compiler and CMake 3.20 or newer. The first build fetches GoogleTest.

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Run these as separate commands on Linux. Each command opens the same log.

```bash
./build/kv demo-db put fruit pear
./build/kv demo-db get fruit
./build/kv demo-db del fruit
```

## How it works

Start with [kv_store.cpp](src/kv_store.cpp). A write appends a record and updates an in-memory map. Opening the store replays the records in order. A checksum helps detect damaged records, and startup discards a truncated final record.

## Try changing it

Put two values under the same key, close the program, and read the key back. Then delete the key and check that the next invocation reports it missing.

## Scope

Open a store from one process at a time. The exercise covers ordinary restarts and truncated records. It does not force each write to disk or compact old entries.
