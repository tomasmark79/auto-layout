#include <AutoLayoutLib/Core/LayoutMap.hpp>
#include <gtest/gtest.h>

using namespace autolayout::core;

TEST(LayoutMapCzenglishTest, MapsUsKeysToCzenglishAndBack) {
  LayoutMap map(LayoutMap::makeCzenglishProfile());

  EXPECT_EQ(map.profile().id, "czenglish");
  EXPECT_EQ(map.profile().xkbLayout, "cze");
  EXPECT_TRUE(map.profile().isQwerty);

  // All 12 keys differing from US without Shift.
  EXPECT_EQ(map.mapUsToLocal("1234567890[;"), "ťěščřžýáíéúů");
  EXPECT_EQ(map.mapLocalToUs("ťěščřžýáíéúů"), "1234567890[;");

  // QWERTY guarantee: y and z stay unchanged.
  EXPECT_EQ(map.mapUsToLocal("yz"), "yz");
  EXPECT_EQ(map.mapLocalToUs("yz"), "yz");
}
