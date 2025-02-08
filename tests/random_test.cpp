#include <map>
#include <optional>
#include <random>
#include <vector>

#include "kv_store.h"
#include "test_util.h"

namespace {

using Random = std::mt19937;

int random_int(Random& random, int low, int high) {
  return std::uniform_int_distribution<int>(low, high)(random);
}

std::string random_bytes(Random& random, int size) {
  std::string bytes(static_cast<std::size_t>(size), '\0');
  for (char& byte : bytes) byte = static_cast<char>(random_int(random, 0, 255));
  return bytes;
}

void expect_equal(const KvStore& store, const std::map<std::string, std::string>& model) {
  // With equal sizes and every key of the model found, there is no extra key.
  ASSERT_EQ(store.size(), model.size());
  for (const auto& [key, value] : model) ASSERT_EQ(store.get(key), value);
}

}  // namespace

// Does the same random operations on the store and on a std::map, which is simple
// enough to trust, and checks that they always agree.
TEST(Random, HundredThousandOperationsMatchAMap) {
  constexpr int kSeed = 2024;
  Random random(kSeed);
  TempFolder folder;
  std::map<std::string, std::string> model;

  // Few enough keys that most operations meet one that was used before.
  std::vector<std::string> keys;
  for (int i = 0; i < 300; ++i) {
    keys.push_back(random_bytes(random, random_int(random, 1, 40)));
  }
  keys.push_back(random_bytes(random, kMaxKeySize));

  std::optional<KvStore> store(std::in_place, folder.path());
  int reopenings = 0;
  int compactions = 0;
  for (int operation = 0; operation < 100'000; ++operation) {
    SCOPED_TRACE("operation " + std::to_string(operation));
    const std::string& key = keys[random() % keys.size()];
    const int choice = random_int(random, 1, 1000);
    if (choice <= 3) {
      store.reset();  // releases the lock, so this must come first
      const auto mode = static_cast<SyncMode>(random_int(random, 0, 2));
      store.emplace(folder.path(), mode, 10);
      ++reopenings;
      ASSERT_EQ(store->discarded_bytes(), 0u);
      ASSERT_NO_FATAL_FAILURE(expect_equal(*store, model));
    } else if (choice <= 6) {
      store->compact();
      ++compactions;
      ASSERT_NO_FATAL_FAILURE(expect_equal(*store, model));
    } else if (choice <= 500) {
      const bool large = random_int(random, 1, 1000) == 1;
      const std::string value =
          random_bytes(random, large ? 100'000 : random_int(random, 0, 100));
      store->put(key, value);
      model[key] = value;
    } else if (choice <= 750) {
      ASSERT_EQ(store->del(key), model.erase(key) == 1);
    } else {
      const auto found = model.find(key);
      const auto expected =
          found == model.end() ? std::nullopt : std::optional(found->second);
      ASSERT_EQ(store->get(key), expected);
    }
  }
  store.reset();
  store.emplace(folder.path());
  expect_equal(*store, model);
  EXPECT_GT(reopenings, 200);
  EXPECT_GT(compactions, 200);
}
