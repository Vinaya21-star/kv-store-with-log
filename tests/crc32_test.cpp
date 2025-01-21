#include "crc32.h"

#include <gtest/gtest.h>

#include <string>

TEST(Crc32, MatchesPublishedValues) {
  EXPECT_EQ(crc32(""), 0u);
  EXPECT_EQ(crc32("123456789"), 0xCBF43926u);  // the standard check value
  EXPECT_EQ(crc32("The quick brown fox jumps over the lazy dog"), 0x414FA339u);
}

TEST(Crc32, PiecesGiveTheSameResultAsTheWhole) {
  const std::string whole = "123456789";
  for (std::size_t split = 0; split <= whole.size(); ++split) {
    EXPECT_EQ(crc32(whole.substr(split), crc32(whole.substr(0, split))), 0xCBF43926u);
  }
}

TEST(Crc32, DetectsEverySingleBitFlip) {
  const std::string original(40, '\0');
  for (std::size_t bit = 0; bit < original.size() * 8; ++bit) {
    std::string damaged = original;
    damaged[bit / 8] = static_cast<char>(1 << (bit % 8));
    EXPECT_NE(crc32(damaged), crc32(original)) << "bit " << bit;
  }
}
