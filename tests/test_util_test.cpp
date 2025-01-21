#include "test_util.h"

using namespace std::string_literals;

TEST(TestUtil, FileBytesRoundTrip) {
  TempFolder folder;
  const std::string bytes = "zero\0newline\n\xff"s;
  write_file(folder.file("data"), bytes);
  EXPECT_EQ(read_file(folder.file("data")), bytes);
}

TEST(TestUtil, TempFolderIsRemoved) {
  std::string path;
  {
    TempFolder folder;
    path = folder.path();
    EXPECT_TRUE(std::filesystem::is_directory(path));
  }
  EXPECT_FALSE(std::filesystem::exists(path));
}
