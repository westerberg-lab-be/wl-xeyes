#include "xeyes/version.hpp"

#include <gtest/gtest.h>

// A literal, not the macro the function returns: the test must be able to disagree with the code.
TEST(Version, IsTheDeclaredOne) { EXPECT_EQ(xeyes::version(), "0.0.1"); }
