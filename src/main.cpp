#include <exception>
#include <iostream>
#include <string_view>

#include "kv_store.h"

int main(int argc, char** argv) {
  const std::string_view command = argc > 2 ? argv[2] : "";
  const bool put = command == "put" && argc == 5;
  const bool get = command == "get" && argc == 4;
  const bool del = command == "del" && argc == 4;
  if (!put && !get && !del) {
    std::cerr << "Usage: kv <folder> put <key> <value>\n"
              << "       kv <folder> get|del <key>\n";
    return 2;
  }

  try {
    KvStore store(argv[1]);
    if (put) {
      store.put(argv[3], argv[4]);
      return 0;
    }
    if (get) {
      if (auto value = store.get(argv[3])) {
        std::cout << *value << '\n';
        return 0;
      }
    } else if (store.del(argv[3])) {
      return 0;
    }
    std::cerr << "Key not found\n";
    return 1;
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
