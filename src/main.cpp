// The command-line interface:
//
//   kv <folder> put <key> <value>
//   kv <folder> get <key>
//   kv <folder> del <key>
//   kv <folder> compact
//
// Exit status: 0 for success, 1 if the key doesn't exist, 2 for any error.

#include <exception>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "kv_store.h"

namespace {

constexpr int kSuccess = 0;
constexpr int kKeyNotFound = 1;
constexpr int kError = 2;

int report_missing(const std::string& key) {
  std::cerr << "kv: no such key: " << key << '\n';
  return kKeyNotFound;
}

int run(const std::vector<std::string>& args) {
  const std::string command = args.size() >= 2 ? args[1] : "";
  const bool valid = (command == "put" && args.size() == 4) ||
                     (command == "get" && args.size() == 3) ||
                     (command == "del" && args.size() == 3) ||
                     (command == "compact" && args.size() == 2);
  if (!valid) {
    std::cerr << "usage: kv <folder> put <key> <value>\n"
                 "       kv <folder> get <key>\n"
                 "       kv <folder> del <key>\n"
                 "       kv <folder> compact\n";
    return kError;
  }

  // Each run makes at most one change, so there is nothing to gain from syncing
  // less often than always.
  KvStore store(args[0], SyncMode::Always);
  if (store.discarded_bytes() > 0) {
    std::cerr << "kv: removed a half-finished write of " << store.discarded_bytes()
              << " bytes from the end of the log\n";
  }

  if (command == "put") {
    store.put(args[2], args[3]);
  } else if (command == "get") {
    const std::optional<std::string> value = store.get(args[2]);
    if (!value) return report_missing(args[2]);
    std::cout << *value << '\n' << std::flush;
    if (!std::cout) throw std::runtime_error("cannot write the value to the output");
  } else if (command == "del") {
    if (!store.del(args[2])) return report_missing(args[2]);
  } else {
    store.compact();
  }
  return kSuccess;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    return run(std::vector<std::string>(argv + 1, argv + argc));
  } catch (const std::exception& error) {
    std::cerr << "kv: " << error.what() << '\n';
    return kError;
  }
}
