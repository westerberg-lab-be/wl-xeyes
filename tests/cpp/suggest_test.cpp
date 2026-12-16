// What is suggested for the plain eye, and when there is nothing to go by. Ten simulated eyes: tests/test_suggest.py.
#include "xeyes/suggest.hpp"

#include <gtest/gtest.h>

#include <algorithm>

#include "plain_eye.hpp"

namespace xeyes {
namespace {

const CameraFacts kCamera{"test", kWide, kHigh, 9, kUm, 1000, 0.95, 8, 4.7, 19557, 0.1, 0.2, 35, 25};

std::vector<Picture> looking_about(std::size_t count) {
  std::vector<Picture> out;
  for (std::size_t k = 0; k < count; ++k) out.push_back(eye(195 + static_cast<double>(k % 5), 168 + static_cast<double>(k % 3)));
  return out;
}

const SuggestedSetting* one(const Suggestion& all, const std::string& name) {
  const auto at = std::find_if(all.settings.begin(), all.settings.end(), [&](const SuggestedSetting& s) { return s.name == name; });
  return at == all.settings.end() ? nullptr : &*at;
}

TEST(Suggest, good_settings_stay) {
  const auto images = looking_about(30);
  const Suggestion said = suggest(images, kCamera, 25, {}, {});
  EXPECT_EQ(said.now.good_percent, 100);
  EXPECT_EQ(said.good_percent, 100);
  EXPECT_TRUE(said.settings.empty()) << said.settings.front().name;
  EXPECT_NE(said.why, "");
  EXPECT_NEAR(said.now.pupil_mm, 4.2, 0.1);
  EXPECT_GT(said.now.p4_snr, 30);
  EXPECT_NEAR(said.now.noise_dn, 2, 0.3);
}

TEST(Suggest, finds_a_fine_reflection_that_lies_elsewhere) {
  const auto images = looking_about(30);
  Settings find;
  find.p4_model[0] -= 0.5, find.p4_model[3] += 0.4;
  const Suggestion said = suggest(images, kCamera, 25, find, {});
  EXPECT_LT(said.now.good_percent, 5);
  EXPECT_GE(said.good_percent, 98);
  const SuggestedSetting* const model = one(said, "p4_model");
  ASSERT_TRUE(model);
  EXPECT_EQ(model->was[0], find.p4_model[0]);
  EXPECT_NE(model->why.find("learn"), std::string::npos);
  for (const SuggestedSetting& s : said.settings) EXPECT_NE(s.was, s.is) << s.name;
}

TEST(Suggest, what_gains_nothing_is_not_suggested) {
  const auto images = looking_about(30);
  Settings find;
  find.p4_model[0] -= 0.1;  // not where P4 is, but near enough to find it every time
  const Suggestion said = suggest(images, kCamera, 25, find, {});
  EXPECT_EQ(said.now.good_percent, 100);
  EXPECT_TRUE(said.settings.empty()) << said.settings.front().name;
  EXPECT_NE(said.why.find("nothing better was found"), std::string::npos) << said.why;
}

TEST(Suggest, says_why_it_cannot) {
  EXPECT_NE(suggest({}, kCamera, 25, {}, {}).why.find("too few"), std::string::npos);
  EXPECT_NE(suggest(looking_about(19), kCamera, 25, {}, {}).why.find("too few"), std::string::npos);
  const std::vector<Picture> dark(40, Picture(kWide * kHigh, 12));
  const Suggestion said = suggest(dark, kCamera, 25, {}, {});
  EXPECT_TRUE(said.settings.empty());
  EXPECT_NE(said.why.find("lamp"), std::string::npos) << said.why;
  EXPECT_EQ(said.now.open, 0U);
}

}  // namespace
}  // namespace xeyes
