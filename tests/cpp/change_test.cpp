// Settings and recordings that change while images come: at one pulse, for both eyes, the samples and the files alike.
#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "allocations.hpp"
#include "folder.hpp"
#include "hand_rig.hpp"
#include "plain_eye.hpp"
#include "rows.hpp"
#include "xeyes/track.hpp"

namespace xeyes {
namespace {

using live::Mark;

Setup two_eyes() {
  Setup out;
  out.number = 3;
  for (auto& eye : out.eyes) eye.camera = at_rate();
  return out;
}

/// Settings under which no P4 is bright enough, so that a sample shows which it was measured with.
Tracker::Change blind(std::uint32_t number) {
  Tracker::Change out;
  for (Limits& judge : out.judge) judge.p4_min_snr = 1e6;
  out.number = number;
  return out;
}

struct Changing : testing::Test {
  SteppedClock clock;
  std::unique_ptr<Rig> rig = std::make_unique<Rig>(Tracker::Options{.in_step = true, .clock = clock});
  const Picture picture = eye();
  std::int64_t at = 0;
  std::uint64_t settled_to = 0;

  void give(std::uint64_t pulse) { rig->both(pulse, at += kMs, picture); }
  live::Message read() {
    const auto message = rig->message();
    EXPECT_TRUE(message);
    return message.value_or(live::Message{});
  }
  live::Message one(std::uint64_t pulse) {
    give(pulse);
    return read();
  }
  bool settled() {
    return comes([&] { return rig->tracker->settled(); });
  }
};

TEST_F(Changing, both_eyes_and_the_number_change_at_the_pulse_that_was_asked_for) {
  EXPECT_EQ(one(1).samples[0].left.fine_mark, Mark::good);
  const auto from = rig->tracker->change(blind(8), 5);
  ASSERT_EQ(from, 6U);
  EXPECT_EQ(rig->tracker->change(blind(9)), std::nullopt) << "one at a time";
  for (std::uint64_t pulse = 2; pulse <= 9; ++pulse) {
    const live::Message message = one(pulse);
    ASSERT_EQ(message.samples[0].pulse, pulse);
    const bool now = pulse >= 6;
    EXPECT_EQ(message.settings, now ? 8U : 0U) << pulse;
    EXPECT_EQ(message.samples[0].left.fine_mark, now ? Mark::p4_lost : Mark::good) << pulse;
    EXPECT_EQ(message.samples[0].right.fine_mark, now ? Mark::p4_lost : Mark::good) << pulse;
    // One message has one settings number, so none from before goes along with the new one.
    ASSERT_GE(message.count, 1);
    for (std::size_t k = 0; k < message.count; ++k) EXPECT_EQ(message.samples[k].pulse >= 6, now) << pulse;
  }
  ASSERT_TRUE(settled());
  EXPECT_EQ(rig->tracker->change(blind(9), 3), 10U) << "pulse 3 has gone by";
  rig->end();
}

TEST_F(Changing, a_count_that_starts_over_brings_it_at_once) {
  one(500);
  ASSERT_EQ(rig->tracker->change(blind(8), 900), 901U);
  EXPECT_EQ(one(501).settings, 0U);
  const live::Message over = one(3);
  EXPECT_NE(over.run, kRun);
  EXPECT_EQ(over.settings, 8U);
  EXPECT_EQ(over.samples[0].left.fine_mark, Mark::p4_lost);
  rig->end();
}

/// The left camera's count alone starts over, and the settings change while the right one is not believed. When it is
/// again, its first image was still measured with the old settings, and belongs to no message that names the new ones.
TEST_F(Changing, an_eye_that_is_believed_again_says_nothing_with_old_settings) {
  for (std::uint64_t pulse = 1; pulse <= 3; ++pulse) one(pulse);
  rig->left->give(1, at += kMs, picture);
  ASSERT_TRUE(comes([&] { return rig->tracker->counts().new_runs == 1; }));
  ASSERT_EQ(rig->tracker->change(blind(8)), 2U);
  for (std::uint64_t pulse = 4; pulse <= 75; ++pulse) give(pulse);
  std::uint64_t pulse = 0, believed = 0;
  while (pulse < 75 && !HasFailure()) {
    const live::Message message = read();
    if (message.settings != 8) continue;
    pulse = message.samples[0].pulse;
    EXPECT_NE(message.samples[0].right.fine_mark, Mark::good) << pulse;
    believed += message.samples[0].right.fine_mark == Mark::p4_lost;
  }
  EXPECT_GT(believed, 3U);
  EXPECT_LT(believed, 10U);
  rig->end();
}

/// What is new was made by whoever asked, before the eyes' threads take it up.
TEST_F(Changing, the_path_asks_for_no_memory_to_take_it_up) {
  const auto asked_in = [&](std::uint64_t pulse) {
    const std::size_t before = allocations();
    one(pulse);
    return allocations() - before;
  };
  for (std::uint64_t pulse = 1; pulse <= 10; ++pulse) one(pulse);
  ASSERT_EQ(rig->tracker->change(blind(8), 12), 13U);
  const std::size_t usual = asked_in(11);  // this test's own camera and socket
  EXPECT_EQ(asked_in(12), usual);
  EXPECT_EQ(asked_in(13), usual);
  EXPECT_EQ(asked_in(14), usual);
  rig->end();
}

TEST_F(Changing, what_cannot_be_used_changes_nothing) {
  one(1);
  Tracker::Change bad = blind(8);
  bad.find[1].fit_steps = 0;
  EXPECT_THROW(rig->tracker->change(bad), std::invalid_argument);
  bad = blind(8);
  bad.judge[0].p4_edge_mm = -1;
  EXPECT_THROW(rig->tracker->change(bad), std::invalid_argument);
  EXPECT_TRUE(rig->tracker->settled());
  const live::Message next = one(2);
  EXPECT_EQ(next.settings, 0U);
  EXPECT_EQ(next.samples[0].right.fine_mark, Mark::good);
  rig->end();
}

TEST_F(Changing, a_camera_without_images_holds_nothing_up) {
  one(1);
  ASSERT_TRUE(rig->tracker->change(blind(8)));
  EXPECT_TRUE(settled()) << "neither eye's next image came";
  EXPECT_EQ(one(2).settings, 8U);
  rig->left->end("end of file");
  ASSERT_TRUE(comes([&] { return rig->tracker->over(Eye::left).has_value(); }));
  ASSERT_TRUE(rig->tracker->change(blind(9)));
  EXPECT_TRUE(settled()) << "one camera is gone for good";
  rig->right->give(3, at += kMs, picture);
  EXPECT_EQ(read().settings, 9U);
  rig->end();
  EXPECT_TRUE(rig->tracker->settled());
}

TEST_F(Changing, a_recording_begins_and_ends_between_two_images) {
  const Folder first;
  one(1);
  Recorder a(first.places(), two_eyes(), Keep::full, {}, clock);
  ASSERT_EQ(rig->tracker->record(&a), 2U);
  one(2), one(3);
  ASSERT_TRUE(settled());
  ASSERT_EQ(rig->tracker->record(nullptr), 4U);
  EXPECT_EQ(rig->tracker->record(nullptr), std::nullopt);
  one(4);
  ASSERT_TRUE(settled());
  a.close();
  ASSERT_TRUE(a.wait(30s));
  one(5);
  Recorder b(first.places(), two_eyes(), Keep::full, {}, clock);
  ASSERT_EQ(rig->tracker->record(&b), 6U);
  one(6);
  rig->end();
  b.close();
  ASSERT_TRUE(b.wait(30s));
  EXPECT_TRUE(a.closed() && b.closed());
  const RowsOnDisk in_a(first.session()), in_b(first.at / "session/xeyes/2");
  ASSERT_EQ(in_a.size(), 2U);
  EXPECT_EQ(in_a.at(0, "pulse"), 2U);
  EXPECT_EQ(in_a.at(1, "pulse"), 3U);
  ASSERT_EQ(in_b.size(), 1U);
  EXPECT_EQ(in_b.at(0, "pulse"), 6U);
  EXPECT_EQ(a.counts().eyes[1].images, 2U);
  EXPECT_EQ(a.counts().not_noted + b.counts().not_noted + a.counts().rows_lost, 0U);
}

TEST_F(Changing, the_rows_carry_the_number_from_the_same_pulse) {
  const Folder folder;
  Recorder recorder(folder.places(), two_eyes(), Keep::full, {}, clock);
  one(1);
  ASSERT_TRUE(rig->tracker->record(&recorder));
  one(2);
  ASSERT_EQ(rig->tracker->change(blind(4), 3), 4U);
  for (std::uint64_t pulse = 3; pulse <= 5; ++pulse) one(pulse);
  rig->end();
  recorder.close();
  ASSERT_TRUE(recorder.wait(30s));
  const RowsOnDisk rows(folder.session());
  ASSERT_EQ(rows.size(), 4U);
  std::vector<std::uint32_t> numbers;
  for (std::size_t k = 0; k < 4; ++k) numbers.push_back(rows.at<std::uint32_t>(k, "settings"));
  EXPECT_EQ(numbers, (std::vector<std::uint32_t>{0, 0, 4, 4}));
}

/// Free running, with the two eyes as far apart as their threads bring them: the message's number and the marks agree. It goes on until
/// enough was seen of both settings, however slow the machine: on a slow one most images are passed over, and most of those with a P4
/// come 10 ms or more after the last, so that they wait for the next to agree. One that waits has a P4 as a good one has, and so tells
/// its settings as well.
TEST(ChangingFast, no_sample_is_measured_with_one_and_says_the_other) {
  SocketPair cable;
  const std::vector<Picture> pictures{eye()};
  const auto camera = [&] { return std::make_unique<SimCamera>(at_rate(500), pictures, 500); };
  Tracker tracker({camera(), {}, {}}, {camera(), {}, {}}, std::make_unique<Sender>(cable.give(), live::Message{}), kRun, {});
  tracker.start();
  std::uint32_t changes = 0;
  std::size_t with_p4 = 0, without = 0, wrong = 0;
  const auto enough = [&] { return with_p4 > 100 && without > 100 && changes > 10; };
  const auto limit = std::chrono::steady_clock::now() + 120s;  // to end a test that has gone wrong, and no claim about speed
  while (!enough() && std::chrono::steady_clock::now() < limit && !tracker.wait(1ms)) {
    Tracker::Change to = blind(changes + 1);
    if (changes % 2 == 1) to.judge = {};  // odd numbers are blind
    if (tracker.change(to)) ++changes;
    while (const auto message = cable.take(0)) {
      const live::Sample& s = message->samples[0];
      for (const live::EyeSample* one : {&s.left, &s.right}) {
        const bool lost = one->fine_mark == Mark::p4_lost;
        if (!lost && one->fine_mark != Mark::good && one->fine_mark != Mark::not_believable) continue;
        ++(lost ? without : with_p4);
        wrong += lost != (message->settings % 2 == 1);
      }
    }
  }
  tracker.stop();
  EXPECT_TRUE(tracker.wait(30s));
  EXPECT_EQ(wrong, 0U);
  EXPECT_TRUE(enough()) << with_p4 << " with P4, " << without << " without, " << changes << " changes";
}

}  // namespace
}  // namespace xeyes
