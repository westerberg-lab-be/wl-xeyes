// One change, several threads, one pulse.
#include "at_one_pulse.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace xgaze {
namespace {

using At = AtOnePulse;

TEST(AtOnePulse, what_was_let_through_comes_before) {
  At at;
  EXPECT_EQ(at.pass(At::place(0, 500)), 0);
  EXPECT_EQ(at.change(At::place(0, 300)), At::place(0, 501));
  EXPECT_EQ(at.of(At::place(0, 500)), 0);
  EXPECT_EQ(at.pass(At::place(0, 499)), 0) << "the other eye's image of a pulse already passed";
  EXPECT_EQ(at.pass(At::place(0, 501)), 1);
  EXPECT_EQ(at.newest(), At::place(0, 501));
}

TEST(AtOnePulse, a_change_may_be_asked_for_later) {
  At at;
  at.pass(At::place(0, 500));
  EXPECT_EQ(at.change(At::place(0, 901)), At::place(0, 901));
  EXPECT_EQ(at.without_images(), 0) << "images are still to come that belong before it";
  EXPECT_EQ(at.pass(At::place(0, 900)), 0);
  EXPECT_EQ(at.without_images(), 1);
  EXPECT_EQ(at.pass(At::place(0, 901)), 1);
  EXPECT_EQ(at.change(0), At::place(0, 902));
  EXPECT_EQ(at.of(At::place(0, 901)), 1);
  EXPECT_EQ(at.pass(At::place(0, 902)), 2);
}

TEST(AtOnePulse, a_count_that_starts_over_is_past_it) {
  At at;
  at.pass(At::place(0, 500));
  at.change(At::place(0, 901));
  EXPECT_EQ(at.pass(At::place(1, 3)), 1);
  EXPECT_EQ(At::pulse(At::place(1, 3)), 3U);
}

TEST(AtOnePulse, the_count_of_changes_goes_round) {
  At at;
  for (std::uint32_t k = 1; k <= 70'000; ++k) {
    ASSERT_EQ(at.change(0), At::place(0, 1));
    ASSERT_EQ(at.without_images(), static_cast<std::uint16_t>(k));
  }
  at.pass(At::kLast);
  EXPECT_EQ(at.change(0), std::nullopt) << "no pulse is left";
}

/// However the threads are held up, both cameras' images of one pulse come on the same side of every change.
TEST(AtOnePulse, two_threads_agree_on_every_pulse) {
  constexpr std::uint64_t kPulses = 200'000;
  At at;
  std::atomic<std::uint16_t> over[2] = {0, 0};
  std::vector<std::uint16_t> said[2] = {std::vector<std::uint16_t>(kPulses), std::vector<std::uint16_t>(kPulses)};
  std::vector<std::uint64_t> from;
  // Every so many pulses both threads wait until a change has been made since they got there. Between those gates they race as
  // they will. Without them a busy machine could leave this thread so little time that the cameras' threads had passed every pulse
  // before it made a change or two, and the test showed nothing (in a container with every core busy, 15 runs in 20).
  constexpr std::uint64_t kStretch = 20'000;
  std::atomic<std::uint64_t> arrived[2] = {0, 0}, released{0};
  {
    std::vector<std::jthread> threads;
    for (int k = 0; k < 2; ++k) {
      threads.emplace_back([&, k] {
        for (std::uint64_t pulse = 0; pulse < kPulses; ++pulse) {
          if (pulse > 0 && pulse % kStretch == 0) {
            arrived[k].store(pulse / kStretch, std::memory_order_release);
            while (released.load(std::memory_order_acquire) < pulse / kStretch) std::this_thread::yield();
          }
          said[k][pulse] = at.pass(pulse);
          over[k].store(said[k][pulse], std::memory_order_release);
        }
      });
    }
    for (std::uint64_t gate = 1; at.newest() + 1'000 < kPulses;) {
      if (over[0] == at.changes() && over[1] == at.changes()) from.push_back(*at.change(0));
      // Both wait at the gate, and a change was made after their last pulse: it is one they have not yet passed.
      if (arrived[0] >= gate && arrived[1] >= gate && (over[0] != at.changes() || over[1] != at.changes())) released.store(gate++, std::memory_order_release);
    }
  }
  std::size_t wrong = 0;
  for (int k = 0; k < 2; ++k) {
    std::size_t change = 0;
    for (std::uint64_t pulse = 0; pulse < kPulses; ++pulse) {
      while (change < from.size() && pulse >= from[change]) ++change;
      wrong += said[k][pulse] != static_cast<std::uint16_t>(change);
    }
  }
  // An image a whole change behind the other eye's cannot happen here: no change is made before both went over.
  EXPECT_EQ(wrong, 0U);
  EXPECT_GE(from.size(), kPulses / kStretch - 1) << "a change at every gate";
}

}  // namespace
}  // namespace xgaze
