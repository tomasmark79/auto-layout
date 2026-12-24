#include <AutoLayoutLib/Adapters/Win32Helpers.hpp>
#include <gtest/gtest.h>

using namespace autolayout::adapters;
using namespace autolayout::protocol;

TEST(Win32AdapterTest, SelectsFirstCzechKeyboardInOrder) {
  const std::vector<std::uint64_t> hkls = {
      0x04090409ULL, // English (US)
      0xA0010405ULL, // Custom MSKLC Czech (czenglish) - first Czech
      0x00010405ULL, // Standard Czech (QWERTZ) - second Czech
  };
  const auto sel = selectWin32Layouts(hkls);
  ASSERT_TRUE(sel.czHkl.has_value());
  EXPECT_EQ(*sel.czHkl, 0xA0010405ULL);
  ASSERT_TRUE(sel.enHkl.has_value());
  EXPECT_EQ(*sel.enHkl, 0x04090409ULL);
}

TEST(Win32AdapterTest, HandlesCzechFirstAndPrefersEnUsOverUk) {
  const std::vector<std::uint64_t> hkls = {
      0x04050405ULL, // Czech first
      0x08090809ULL, // English (UK)
      0x04090409ULL, // English (US) - preferred
  };
  const auto sel = selectWin32Layouts(hkls);
  ASSERT_TRUE(sel.czHkl.has_value());
  EXPECT_EQ(*sel.czHkl, 0x04050405ULL);
  ASSERT_TRUE(sel.enHkl.has_value());
  EXPECT_EQ(*sel.enHkl, 0x04090409ULL);
}

TEST(Win32AdapterTest, MissingCzechKeyboardYieldsNullopt) {
  const std::vector<std::uint64_t> hkls = {0x08090809ULL};
  const auto sel = selectWin32Layouts(hkls);
  EXPECT_FALSE(sel.czHkl.has_value());
  ASSERT_TRUE(sel.enHkl.has_value());
  EXPECT_EQ(*sel.enHkl, 0x08090809ULL);
}

TEST(Win32AdapterTest, ClassifiesHklHandles) {
  EXPECT_EQ(classifyWin32Hkl(0x04050405ULL), "cze");
  EXPECT_EQ(classifyWin32Hkl(0xA0010405ULL), "cze");
  EXPECT_EQ(classifyWin32Hkl(0x04090409ULL), "us");
  EXPECT_EQ(classifyWin32Hkl(0x08090809ULL), "us");
}

TEST(Win32AdapterTest, ClassifiesWindowsProcesses) {
  EXPECT_EQ(classifyWindowsProcess("WindowsTerminal.exe"), ContentPurpose::Terminal);
  EXPECT_EQ(classifyWindowsProcess("C:\\Windows\\System32\\cmd.exe"), ContentPurpose::Terminal);
  EXPECT_EQ(classifyWindowsProcess("pwsh.exe"), ContentPurpose::Terminal);
  EXPECT_EQ(classifyWindowsProcess("mstsc.exe"), ContentPurpose::Terminal);
  EXPECT_EQ(classifyWindowsProcess("rustdesk.exe"), ContentPurpose::Terminal);
  EXPECT_EQ(classifyWindowsProcess("KeePassXC.exe"), ContentPurpose::Password);
  EXPECT_EQ(classifyWindowsProcess("C:\\Program Files\\Bitwarden\\Bitwarden.exe"),
            ContentPurpose::Password);
  EXPECT_EQ(classifyWindowsProcess("notepad.exe"), ContentPurpose::Normal);
  EXPECT_EQ(classifyWindowsProcess("Code.exe"), ContentPurpose::Normal);
  EXPECT_EQ(classifyWindowsProcess("chrome.exe"), ContentPurpose::Normal);
}
