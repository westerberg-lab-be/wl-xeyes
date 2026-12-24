// When a tracker is started again, and when not: every case by itself, on a clock that the test moves. Real programs are
// killed and frozen in tests/test_faults.py.
#include "restarter.hpp"

#include <gtest/gtest.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <cmath>
#include <csignal>
#include <string>
#include <thread>
#include <vector>

#include "kept.hpp"
#include "xgaze/camera.hpp"

namespace xgaze {
namespace {

constexpr std::int64_t kMsNs = 1'000'000, kSecond = 1'000 * kMsNs;

/// A tracker that does what the test says.
struct Pretend final : Restarter::Program {
  std::int64_t now = 100 * kSecond;
  std::int64_t alive = 0, sent = 0;
  bool there = false, sends = true, lives = true;
  bool heeds = true, dies = true;  // ends when asked to; when ended at once
  std::string how, cannot;
  struct Start {
    std::uint32_t restarts;
    std::string why, who;
    std::int64_t at;
  };
  std::vector<Start> starts;
  std::vector<bool> ends;  // at once?

  std::string start(std::uint32_t restarts, const std::string& why, const std::string& who) override {
    EXPECT_FALSE(there) << "two at once";
    starts.push_back({restarts, why, who, now});
    if (!cannot.empty()) return cannot;
    there = true, alive = sent = 0, how.clear();
    return {};
  }
  std::optional<std::string> gone() override { return there ? std::nullopt : std::optional(how); }
  void end(bool at_once) override {
    ends.push_back(at_once);
    if (at_once ? dies : heeds) dead("ended");
  }
  std::int64_t alive_ns() const override { return alive; }
  std::int64_t sent_ns() const override { return sent; }
  void dead(const std::string& why) { there = false, how = why; }
};

struct Watch {
  Pretend program;
  Restarter restarter;
  explicit Watch(Restarter::Limits limits = {}) : restarter(program, limits) {}
  /// So long, looked at every 20 ms.
  void pass(double s) {
    for (const std::int64_t until = program.now + std::llround(s * 1e9); program.now < until;) {
      program.now += 20 * kMsNs;
      if (program.there && program.lives) program.alive = program.now;
      if (program.there && program.lives && program.sends) program.sent = program.now;
      restarter.look(program.now);
    }
  }
  Restarter::Is is() const { return restarter.is(); }
};
using Is = Restarter::Is;

TEST(Restarter, one_that_runs_is_left_alone) {
  Watch w;
  w.pass(100);
  EXPECT_EQ(w.is(), Is::running);
  EXPECT_EQ(w.program.starts.size(), 1U);
  EXPECT_TRUE(w.program.ends.empty());
  EXPECT_EQ(w.restarter.restarts(), 0U);
  EXPECT_EQ(w.restarter.reason(), "");
}

TEST(Restarter, one_that_went_is_started_again_and_told_why) {
  Watch w;
  w.pass(5);
  w.program.dead("killed");
  w.pass(0.04);
  EXPECT_EQ(w.is(), Is::running);
  ASSERT_EQ(w.program.starts.size(), 2U);
  EXPECT_EQ(w.program.starts[1].restarts, 1U);
  EXPECT_EQ(w.program.starts[1].why, "killed");
  EXPECT_EQ(w.program.starts[1].who, "");
  EXPECT_EQ(w.restarter.reason(), "killed");
}

TEST(Restarter, the_fourth_stop_in_ten_minutes_stays_down) {
  Watch w;
  w.pass(5);
  for (int k = 0; k < 3; ++k) {
    w.program.dead("killed");
    w.pass(10);
    EXPECT_EQ(w.is(), Is::running) << k;
  }
  w.program.dead("killed, and this is the last");
  w.pass(5'000);
  EXPECT_EQ(w.is(), Is::stopped) << "also long after the ten minutes";
  EXPECT_EQ(w.program.starts.size(), 4U);
  EXPECT_EQ(w.restarter.reason(), "it stopped 4 times in 10 minutes, and is not started again until a person says so. The last time: killed, and this is the last");
  // A person starts it, and it has its three again.
  EXPECT_EQ(w.restarter.again("a tester", w.program.now), "");
  EXPECT_EQ(w.is(), Is::running);
  EXPECT_EQ(w.program.starts.back().who, "a tester");
  for (int k = 0; k < 3; ++k) {
    w.program.dead("killed");
    w.pass(10);
    EXPECT_EQ(w.is(), Is::running) << k;
  }
}

TEST(Restarter, stops_longer_ago_than_ten_minutes_are_forgotten) {
  Watch w;
  for (int k = 0; k < 9; ++k) {
    w.pass(3.5 * 60);  // two and a bit in any ten minutes
    w.program.dead("killed");
    w.pass(3);
    EXPECT_EQ(w.is(), Is::running) << k;
  }
}

TEST(Restarter, each_start_waits_longer_than_the_one_before) {
  Watch w;
  w.pass(5);
  for (const double waits : {0.0, 1.0, 2.0}) {
    w.program.dead("killed");
    const std::int64_t at = w.program.now;
    const std::size_t before = w.program.starts.size();
    w.pass(0.5);
    EXPECT_EQ(w.is(), waits == 0 ? Is::running : Is::restarting);
    w.pass(5);
    ASSERT_EQ(w.program.starts.size(), before + 1);
    EXPECT_NEAR(static_cast<double>(w.program.starts.back().at - at) / 1e9, waits, 0.05);
  }
}

/// It lives, and answers; but no sample comes.
TEST(Restarter, one_that_stands_still_is_ended_and_started_again) {
  for (const bool lives : {true, false}) {
    Watch w;
    w.pass(5);
    (lives ? w.program.sends : w.program.lives) = false;
    w.program.heeds = false;  // too still to end in order
    w.pass(0.9);
    EXPECT_TRUE(w.program.ends.empty()) << "a second is not over";
    w.pass(0.2);
    EXPECT_EQ(w.program.ends, (std::vector{false}));
    EXPECT_EQ(w.is(), Is::restarting);
    w.pass(1.8);
    EXPECT_EQ(w.program.starts.size(), 1U) << "the first still has the cameras";
    w.pass(0.4);
    EXPECT_EQ(w.program.ends, (std::vector{false, true}));
    ASSERT_EQ(w.program.starts.size(), 2U);
    EXPECT_EQ(w.program.starts[1].why, "it stood still: no sample for 1 s");
    w.pass(5);
    EXPECT_EQ(w.program.starts.size(), 2U) << "before its first sample there is no silence: cameras that rest burn no restart";
    EXPECT_EQ(w.is(), lives ? Is::running : Is::running);
  }
}

TEST(Restarter, one_that_gives_no_sign_of_life_is_ended) {
  Watch w;
  w.program.lives = false;
  w.pass(9.9);
  EXPECT_TRUE(w.program.ends.empty());
  w.pass(0.3);
  EXPECT_EQ(w.program.ends, (std::vector{false}));
  EXPECT_EQ(w.program.starts.size(), 2U);
  EXPECT_EQ(w.restarter.reason(), "it stood still before its first sample: no sign of life for 10 s");
}

/// Its drive does not answer, and the system cannot end it: it has the cameras until it can.
TEST(Restarter, no_second_one_while_the_first_cannot_be_ended) {
  Watch w;
  w.pass(5);
  w.program.sends = w.program.heeds = w.program.dies = false;
  w.pass(1'000);
  EXPECT_EQ(w.program.starts.size(), 1U);
  EXPECT_EQ(w.program.ends, (std::vector{false, true}));
  EXPECT_EQ(w.is(), Is::stopped);
  EXPECT_NE(w.restarter.reason().find("cannot be ended"), std::string::npos) << w.restarter.reason();
  EXPECT_NE(w.restarter.again("a tester", w.program.now), "");
  EXPECT_EQ(w.program.starts.size(), 1U);
  w.program.dead("ended");  // the drive came back
  w.program.sends = true;
  w.pass(1);
  EXPECT_EQ(w.is(), Is::running);
  EXPECT_EQ(w.program.starts.size(), 2U);
}

/// This program, or the whole PC, stood still: the tracker had no time to send anything either.
TEST(Restarter, its_own_standing_still_is_not_the_trackers) {
  Watch w;
  w.pass(5);
  w.program.now += 60 * kSecond;
  w.restarter.look(w.program.now);
  EXPECT_TRUE(w.program.ends.empty());
  w.pass(5);
  EXPECT_TRUE(w.program.ends.empty());
  w.program.now += 60 * kSecond, w.program.sends = false;
  w.pass(1.2);
  EXPECT_EQ(w.program.ends.size(), 1U) << "but it gets one second, and no more";
}

TEST(Restarter, one_asked_for_is_no_fault) {
  Watch w;
  for (int k = 0; k < 10; ++k) {
    w.pass(5);
    EXPECT_EQ(w.restarter.again("wl-xcon", w.program.now), "");
    EXPECT_NE(w.restarter.again("wl-xcon", w.program.now), "") << "one is under way";
    w.pass(0.1);
    EXPECT_EQ(w.is(), Is::running);
  }
  EXPECT_EQ(w.program.starts.size(), 11U);
  EXPECT_EQ(w.program.starts.back().why, "asked for by wl-xcon");
  EXPECT_EQ(w.program.starts.back().who, "wl-xcon");
  EXPECT_EQ(w.restarter.restarts(), 10U);
}

/// Else a console that asks again and again would keep alive what should stay down.
TEST(Restarter, one_asked_for_while_it_runs_forgets_no_fault) {
  Watch w;
  for (int k = 0; k < 3; ++k) {
    w.pass(5);
    w.program.dead("killed");
    w.pass(5);
    EXPECT_EQ(w.restarter.again("wl-xcon", w.program.now), "");
    w.pass(5);
  }
  w.program.dead("killed");
  w.pass(5);
  EXPECT_EQ(w.is(), Is::stopped);
}

TEST(Restarter, its_files_get_their_time_when_a_person_ends_it) {
  Watch w;
  w.pass(5);
  w.program.heeds = false;
  EXPECT_EQ(w.restarter.again("a tester", w.program.now), "");
  w.pass(29);
  EXPECT_EQ(w.program.ends, (std::vector{false}));
  w.pass(2);
  EXPECT_EQ(w.program.ends, (std::vector{false, true}));
}

TEST(Restarter, one_that_never_began_says_so) {
  Watch w;
  w.program.lives = false;
  w.pass(0.1);
  w.program.dead("ended by itself with code 2");
  w.restarter.look(w.program.now);
  EXPECT_TRUE(w.restarter.never_began());
  w.pass(5);
  EXPECT_EQ(w.program.starts.size(), 1U);
  Watch later;
  later.pass(5);
  later.program.dead("killed"), later.program.lives = false;
  later.pass(0.1);
  later.program.dead("ended by itself with code 1");
  later.pass(0.1);
  EXPECT_FALSE(later.restarter.never_began()) << "the second";
}

TEST(Restarter, a_start_that_fails_is_a_stop_too) {
  Watch w;
  w.pass(5);
  w.program.cannot = "no such program";
  w.program.dead("killed");
  w.pass(60);
  EXPECT_EQ(w.is(), Is::stopped);
  EXPECT_EQ(w.program.starts.size(), 4U);
  EXPECT_NE(w.restarter.reason().find("no such program"), std::string::npos);
}

TEST(Restarter, ended_for_good_nothing_comes_after) {
  Watch w;
  w.pass(5);
  w.restarter.stop(w.program.now);
  w.pass(5);
  EXPECT_EQ(w.is(), Is::over);
  EXPECT_EQ(w.program.starts.size(), 1U);
  Watch down({.restarts = 0});
  down.pass(1);
  down.program.dead("killed");
  down.pass(1);
  EXPECT_EQ(down.is(), Is::stopped);
  down.restarter.stop(down.program.now);
  EXPECT_EQ(down.is(), Is::over);
}

// What outlives a tracker -----------------------------------------------------------------------------------------

TEST(Kept, the_next_one_reads_what_the_last_one_kept) {
  Kept ours = Kept::made();
  Kept theirs = Kept::at(dup(ours.fd()));
  EXPECT_FALSE(ours.text());
  EXPECT_TRUE(theirs.keep("one"));
  EXPECT_TRUE(theirs.keep("two"));
  EXPECT_EQ(ours.text(), "two");
  EXPECT_TRUE(theirs.keep("three"));
  EXPECT_FALSE(theirs.keep(std::string(Kept::kMost + 1, 'x'))) << "too long";
  EXPECT_EQ(ours.text(), "three");
  EXPECT_TRUE(theirs.keep(std::string(Kept::kMost, 'x')));
  EXPECT_EQ(ours.text()->size(), Kept::kMost);
  theirs.signs().sent_ns = 7, theirs.signs().pictures = 5555;
  theirs.last_words("no such file");
  EXPECT_EQ(ours.signs().sent_ns, 7);
  EXPECT_EQ(ours.last_words(), "no such file");
  ours.starting({3, std::string(5'000, 'w'), "a tester", 42});
  EXPECT_EQ(theirs.signs().sent_ns, 0);
  EXPECT_EQ(theirs.signs().pictures, 5555U);
  EXPECT_EQ(theirs.last_words(), "");
  EXPECT_EQ(theirs.start().restarts, 3U);
  EXPECT_EQ(theirs.start().why.size(), 599U);
  EXPECT_EQ(theirs.start().who, "a tester");
  EXPECT_EQ(theirs.start().by, 42);
  EXPECT_EQ(theirs.text()->size(), Kept::kMost) << "and what is kept stays";
}

/// Whenever it is killed: what is read is whole, and was kept.
TEST(Kept, killed_while_it_keeps_the_one_before_is_still_there) {
  for (int k = 0; k < 20; ++k) {
    const Kept ours = Kept::made();
    Kept same = Kept::at(dup(ours.fd()));
    ASSERT_TRUE(same.keep(std::string(60'000, 'a')));
    const pid_t child = fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
      std::array<char, 60'000> text;
      for (int n = 0;; ++n) {
        text.fill(static_cast<char>('a' + n % 26));
        same.keep({text.data(), text.size()});
      }
    }
    std::this_thread::sleep_for(std::chrono::microseconds(700 + 137 * k));
    kill(child, SIGKILL);
    waitpid(child, nullptr, 0);
    const std::string text = ours.text().value_or("");
    ASSERT_EQ(text.size(), 60'000U);
    EXPECT_EQ(text.find_first_not_of(text[0]), std::string::npos);
  }
}

TEST(Kept, what_is_no_such_memory_is_refused) {
  EXPECT_THROW(Kept::at(-1), std::runtime_error);
  std::array<int, 2> ends;
  ASSERT_EQ(pipe(ends.data()), 0);
  const Descriptor one(ends[0]), other(ends[1]);
  EXPECT_THROW(Kept::at(ends[0]), std::runtime_error);
}

}  // namespace
}  // namespace xgaze
