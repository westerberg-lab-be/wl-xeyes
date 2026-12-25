// One time for two PCs, on a simulated clock and a simulated cable. The stated error is a promise, so nearly every
// test here asks one thing: while a time is trusted, is the truth inside its error?
#include "xgaze/clock.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <tuple>
#include <vector>

#include "allocations.hpp"

namespace xgaze {
namespace {

constexpr std::int64_t kUs = 1'000, kMs = 1'000'000, kSecond = 1'000'000'000;
constexpr std::int64_t kStart = 5'000 * kSecond;  // this PC has been on for a while

double ppm(double n) { return n * 1e-6; }

/// How far the rig's clock is ahead of ours at each of our times, ns.
using Ahead = std::function<double(std::int64_t ours)>;
/// What becomes of a message: ns on the way, or lost.
using Way = std::function<std::optional<std::int64_t>()>;

/// Two PCs and the cable between them, in true time, which is ours.
class World {
 public:
  World(Ahead ahead, Way there, Way back) : ahead_(std::move(ahead)), there_(std::move(there)), back_(std::move(back)) {}

  std::int64_t rig(std::int64_t ours) const { return ours + std::llround(ahead_(ours)); }

  /// On to `until`: a question every 0.1 s, each answer as it comes, and `each` every ms.
  void run(std::int64_t until, const std::function<void(std::int64_t now)>& each) {
    for (; now_ < until; now_ += kMs) {
      for (auto next = on_the_way_.begin(); next != on_the_way_.end() && next->first <= now_; next = on_the_way_.erase(next)) {
        asker.answer(pack(next->second), next->first);
      }
      if ((now_ - kStart) % (100 * kMs) == 0) ask();
      each(now_);
    }
  }

  std::int64_t now() const { return now_; }
  RigTime time(std::int64_t ours) const { return asker.clocks().rig_time(ours); }

  TimeAsker asker{4294967290U};  // the number runs over early
  std::function<int()> copies = [] { return 1; };  // how many of each answer come

 private:
  void ask() {
    TimeMessage message = *unpack_time(asker.ask(now_));
    const auto there = there_();
    if (!there) return;
    message.received = rig(now_ + *there);
    message.answered = rig(now_ + *there + 10 * kUs);
    for (int left = copies(); left > 0; --left) {
      if (const auto back = back_()) on_the_way_.emplace(now_ + *there + 10 * kUs + *back, message);
    }
  }

  Ahead ahead_;
  Way there_, back_;
  std::int64_t now_ = kStart;
  std::multimap<std::int64_t, TimeMessage> on_the_way_;
};

/// 50 to 300 us, and one in a hundred 5 ms: the plan's cable.
Way cable(unsigned seed, std::int64_t more = 0, double lost = 0) {
  return [random = std::mt19937(seed), more, lost]() mutable -> std::optional<std::int64_t> {
    if (std::uniform_real_distribution<double>()(random) < lost) return std::nullopt;
    if (std::uniform_int_distribution<int>(1, 100)(random) == 1) return 5 * kMs + more;
    return std::uniform_int_distribution<std::int64_t>(50 * kUs, 300 * kUs)(random) + more;
  };
}

/// Holds every trusted time to its error, and keeps what there is to say of them.
struct Promise {
  World& world;
  std::int64_t from = kStart, trusted = 0, broken = 0;
  double worst = 0;  // the largest part of the stated error that was used
  std::vector<std::int64_t> errors{}, stated{};

  void operator()(std::int64_t now) {
    const RigTime time = world.time(now);
    if (now < from || !time.trusted) return;
    const std::int64_t off = std::abs(time.ns - world.rig(now));
    ++trusted;
    broken += off > time.error_ns;
    worst = std::max(worst, static_cast<double>(off) / static_cast<double>(time.error_ns));
    errors.push_back(off);
    stated.push_back(time.error_ns);
  }
  /// True and stated, the middle and the most, us: for a person reading the test's output.
  void tell(const std::string& name) {
    ASSERT_FALSE(errors.empty());
    for (auto& [what, all] : {std::pair<std::string, std::vector<std::int64_t>&>{"true", errors}, {"stated", stated}}) {
      std::sort(all.begin(), all.end());
      testing::Test::RecordProperty(name + "_" + what + "_us", std::to_string(static_cast<double>(all[all.size() / 2]) / 1e3) +
                                                                  " middle, " + std::to_string(static_cast<double>(all.back()) / 1e3) + " most");
    }
    testing::Test::RecordProperty(name + "_worst_part_of_the_error", std::to_string(worst));
  }
};

constexpr double kApart = 3.7e9;
Ahead steady(double rate = 40) {
  return [rate](std::int64_t ours) { return kApart + ppm(rate) * static_cast<double>(ours - kStart); };
}

// The rig's clock ------------------------------------------------------------------------------------

TEST(ClockPair, the_offset_is_found) {
  World world(steady(), cable(1), cable(2));
  Promise promise{world, kStart + 5 * kSecond};
  std::int64_t untrusted = 0;
  world.run(kStart + 600 * kSecond, [&](std::int64_t now) {
    promise(now);
    untrusted += now >= promise.from && !world.time(now).trusted;
  });
  EXPECT_EQ(promise.broken, 0);
  EXPECT_EQ(untrusted, 0);
  EXPECT_EQ(world.asker.counts().disagreed, 0U);
  promise.tell("plain");
  ASSERT_FALSE(promise.stated.empty());
  // Tight enough to be worth having: no more than the delay of an ordinary exchange, one way.
  EXPECT_LT(promise.stated[promise.stated.size() / 2], 200 * kUs);
}

TEST(ClockPair, the_error_is_never_less_than_half_the_quickest_round_trip) {
  ClockPair clocks;
  std::mt19937 random(3);
  std::vector<std::int64_t> trips;
  for (int k = 0; k < 400; ++k) {
    const std::int64_t there = std::uniform_int_distribution<std::int64_t>(50 * kUs, 300 * kUs)(random);
    const std::int64_t back = std::uniform_int_distribution<std::int64_t>(50 * kUs, 300 * kUs)(random);
    const std::int64_t t0 = kStart + k * 100 * kMs, t1 = t0 + there, t3 = t1 + 5 * kUs + back;
    ASSERT_EQ(clocks.offer(t0, t1, t1 + 5 * kUs, t3), ClockPair::Offer::taken);
    trips.push_back(there + back);
    const std::size_t kept = std::min<std::size_t>(trips.size(), 101);
    const std::int64_t quickest = *std::min_element(trips.end() - static_cast<std::ptrdiff_t>(kept), trips.end());
    for (const std::int64_t later : {0 * kMs, 50 * kMs, 100 * kMs}) EXPECT_GE(clocks.rig_time(t3 + later).error_ns, quickest / 2);
  }
}

TEST(ClockPair, one_way_slower_is_inside_the_error) {
  for (const std::int64_t more : {200 * kUs, 2 * kMs, 20 * kMs}) {
    for (const bool there : {true, false}) {
      World world(steady(), cable(1, there ? more : 0), cable(2, there ? 0 : more));
      Promise promise{world};
      world.run(kStart + 60 * kSecond, std::ref(promise));
      EXPECT_EQ(promise.broken, 0) << more << (there ? " there" : " back");
      EXPECT_GT(promise.trusted, 55'000);
      promise.tell("slower_by_" + std::to_string(more / kUs) + (there ? "_there" : "_back"));
    }
  }
}

TEST(ClockPair, no_answer_means_not_trusted) {
  bool cut = false;
  const auto until_cut = [&](Way way) { return [&cut, way]() mutable { return cut ? std::nullopt : way(); }; };
  World world(steady(), until_cut(cable(1)), until_cut(cable(2)));
  world.run(kStart + 10 * kSecond, [](std::int64_t) {});
  cut = true;
  std::int64_t last_trusted = 0, last_error = 0;
  const std::int64_t from = world.now();
  world.run(from + 60 * kSecond, [&](std::int64_t now) {
    const RigTime time = world.time(now);
    if (time.trusted) last_trusted = now;
    if (now > from + 10 * kMs) {
      EXPECT_GT(time.error_ns, last_error) << "the error grows all the while";
    }
    last_error = time.error_ns;
    EXPECT_LE(std::abs(time.ns - world.rig(now)), time.error_ns) << "and still holds, with no promise";
  });
  EXPECT_NEAR(static_cast<double>(last_trusted - from), 1.95e9, 0.06e9) << "2 s after the last answer, which came up to 0.1 s before";
  cut = false;
  std::int64_t back = 0;
  const std::int64_t again = world.now();
  Promise promise{world};
  world.run(again + 10 * kSecond, [&](std::int64_t now) {
    promise(now);
    if (back == 0 && world.time(now).trusted) back = now;
  });
  EXPECT_NEAR(static_cast<double>(back - again), 0.95e9, 0.1e9) << "ten answers, for those from before are too old";
  EXPECT_EQ(promise.broken, 0);
}

TEST(ClockPair, silence_is_2_s_to_the_ns) {
  ClockPair clocks;
  EXPECT_FALSE(clocks.map().known());
  EXPECT_EQ(clocks.rig_time(kStart).ns, kStart);
  EXPECT_EQ(clocks.rig_time(kStart).error_ns, kNoError);
  std::int64_t at = kStart;
  for (int k = 1; k <= 10; ++k, at += 100 * kMs) {
    clocks.offer(at, at + 100 * kUs, at + 100 * kUs, at + 200 * kUs);
    EXPECT_TRUE(clocks.map().known());
    EXPECT_EQ(clocks.rig_time(at + 200 * kUs).trusted, k == 10) << k;
  }
  at += 200 * kUs - 100 * kMs;
  EXPECT_TRUE(clocks.rig_time(at + 2 * kSecond).trusted);
  EXPECT_FALSE(clocks.rig_time(at + 2 * kSecond + 1).trusted);
}

/// The rig's clock set, or ours, or the rig's PC started again: the same thing, seen from here.
TEST(ClockPair, the_rigs_clock_stepping_is_seen) {
  for (const double step : {10e6, -10e6, 1e6, -1e6, 0.4e9, 86'400e9, -3.7e9 - 4'990e9}) {
    const std::int64_t at = kStart + 20 * kSecond + 37 * kMs;
    World world([&](std::int64_t ours) { return steady()(ours) + (ours >= at ? step : 0); }, cable(1), cable(2));
    Promise before{world}, after{world, at + kSecond};
    std::int64_t off = 0, back = 0;
    world.run(at, std::ref(before));
    world.run(at + 60 * kSecond, [&](std::int64_t now) {
      after(now);
      const bool trusted = world.time(now).trusted;
      if (off == 0 && !trusted) off = now;
      if (off != 0 && back == 0 && trusted) back = now;
    });
    EXPECT_EQ(before.broken, 0);
    EXPECT_EQ(after.broken, 0) << step;
    ASSERT_NE(off, 0) << step;
    ASSERT_NE(back, 0) << step;
    EXPECT_LT(off - at, kSecond) << step;
    EXPECT_LT(back - at, 5 * kSecond) << step;
    EXPECT_EQ(world.asker.counts().disagreed, 1U) << step;
    RecordProperty("step_of_" + std::to_string(static_cast<long long>(step / 1e6)) + "_ms_noticed_after_ms", static_cast<int>((off - at) / kMs));
  }
}

/// One too small to tell from a slow answer is never noticed. A second later the error holds it all the same.
TEST(ClockPair, a_step_too_small_to_notice_is_inside_the_error_a_second_later) {
  std::mt19937 random(5);
  int noticed = 0;
  double most_wrong = 0;
  for (unsigned turn = 0; turn < 100; ++turn) {
    const double step = std::uniform_real_distribution<double>(-600e3, 600e3)(random);
    const std::int64_t at = kStart + 12 * kSecond + std::uniform_int_distribution<std::int64_t>(0, 100 * kMs)(random);
    World world([&](std::int64_t ours) { return steady()(ours) + (ours >= at ? step : 0); }, cable(2 * turn), cable(2 * turn + 1));
    Promise after{world, at + kSecond + 100 * kMs};
    world.run(at + 14 * kSecond, [&](std::int64_t now) {
      after(now);
      const RigTime time = world.time(now);
      if (time.trusted) most_wrong = std::max(most_wrong, static_cast<double>(std::abs(time.ns - world.rig(now)) - time.error_ns));
    });
    EXPECT_EQ(after.broken, 0) << step;
    noticed += world.asker.counts().disagreed > 0;
  }
  EXPECT_GT(noticed, 0);
  EXPECT_LT(noticed, 100);
  RecordProperty("noticed_of_100", noticed);
  RecordProperty("most_past_the_error_in_that_second_us", std::to_string(most_wrong / 1e3));
}

TEST(ClockPair, lost_repeated_and_older_answers_do_no_harm) {
  std::mt19937 random(7);
  const auto unruly = [&](unsigned seed) {  // a tenth lost, and one in twenty so late that newer ones overtake it
    return [way = cable(seed, 0, 0.1), &random]() mutable {
      auto took = way();
      if (took && std::uniform_int_distribution<int>(1, 20)(random) == 1) *took += std::uniform_int_distribution<std::int64_t>(100 * kMs, 700 * kMs)(random);
      return took;
    };
  };
  World world(steady(), unruly(1), unruly(2));
  world.copies = [&] { return std::uniform_int_distribution<int>(1, 2)(random); };
  Promise promise{world, kStart + 5 * kSecond};
  world.run(kStart + 300 * kSecond, std::ref(promise));
  EXPECT_EQ(promise.broken, 0);
  EXPECT_GT(promise.trusted, 294'000);
  EXPECT_EQ(world.asker.counts().disagreed, 0U);
  EXPECT_GT(world.asker.counts().refused, 500U) << "the second of each two that came";
  EXPECT_LT(world.asker.counts().answered, 2'600U);
  promise.tell("unruly");
}

/// The rates change as two PCs warm, and as each is steered to the time of day.
TEST(ClockPair, clocks_that_drift_with_temperature_are_inside_the_error) {
  const std::map<std::string, Ahead> drifts{
      // 40 +- 15 parts per million, over a minute and a half: 10 parts in 10 s.
      {"warming", [](std::int64_t ours) {
         const double s = static_cast<double>(ours - kStart) / 1e9, turn = 2 * M_PI / 90;
         return kApart + 1e3 * (40 * s + 15 / turn * (1 - std::cos(turn * s)));
       }},
      // The fan starts every 7 s, and the rate is 18 parts another at once.
      {"fan", [](std::int64_t ours) {
         const double s = static_cast<double>(ours - kStart) / 1e9, in = std::fmod(s, 14.0);
         return kApart + 1e3 * (-70 * s + 18 * (std::floor(s / 14) * 7 + std::min(in, 7.0)));
       }}};
  for (const auto& [name, ahead] : drifts) {
    World world(ahead, cable(1), cable(2));
    Promise promise{world, kStart + 5 * kSecond};
    world.run(kStart + 300 * kSecond, std::ref(promise));
    EXPECT_EQ(promise.broken, 0) << name;
    EXPECT_EQ(promise.trusted, 295'000) << name;
    promise.tell(name);
  }
}

/// A clock that a time service drags along fast is trusted only while what is said of it holds.
TEST(ClockPair, a_clock_dragged_along_is_not_believed_for_long) {
  const std::int64_t from = kStart + 20 * kSecond;
  const auto drag = [&](double rate, std::int64_t for_ns) {
    return [=](std::int64_t ours) { return steady()(ours) + ppm(rate) * static_cast<double>(std::clamp<std::int64_t>(ours - from, 0, for_ns)); };
  };
  World fast(drag(80'000, 10 * kSecond), cable(1), cable(2));
  std::int64_t wrong = 0;
  fast.run(from + 10 * kSecond, [&](std::int64_t now) {
    const RigTime time = fast.time(now);
    if (time.trusted && std::abs(time.ns - fast.rig(now)) > time.error_ns) wrong = now - from;
  });
  EXPECT_LT(wrong, kSecond);
  EXPECT_FALSE(fast.time(fast.now()).trusted) << "no two answers agree";
  Promise promise{fast};
  fast.run(from + 30 * kSecond, std::ref(promise));
  EXPECT_GT(promise.trusted, 0) << "and again once it is over";

  World always(steady(700), cable(1), cable(2));
  std::int64_t trusted = 0;
  always.run(kStart + 60 * kSecond, [&](std::int64_t now) { trusted += now > kStart + 6 * kSecond && always.time(now).trusted; });
  EXPECT_EQ(trusted, 0) << "past 500 parts per million it is no clock";
}

TEST(ClockPair, times_no_exchange_can_have_are_refused) {
  constexpr std::int64_t kMost = std::numeric_limits<std::int64_t>::max(), kLeast = std::numeric_limits<std::int64_t>::min();
  ClockPair clocks;
  using Times = std::array<std::int64_t, 4>;
  const std::int64_t t = kStart;
  for (const auto& [t0, t1, t2, t3] : {Times{t, t, t, t - 1}, Times{t, t + 1, t, t + 5}, Times{t, t, t + 2 * kMs, t + kMs}, Times{t, -1, t, t},
                                       Times{t, kMost, kMost, t}, Times{t, kLeast, kMost, t}, Times{t, kLeast, kLeast, t},
                                       Times{-5, t, t, t}, Times{t, t, t, kMost}, Times{t, t, t, t + 2 * kSecond + 1}}) {
    EXPECT_EQ(clocks.offer(t0, t1, t2, t3), ClockPair::Offer::refused) << t0 << " " << t1 << " " << t2 << " " << t3;
    EXPECT_FALSE(clocks.map().known());
  }
  EXPECT_EQ(clocks.offer(t, t, t, t), ClockPair::Offer::taken);
  for (const auto& [keep, best] : {std::pair{0.0, 0.1}, {10.0, 0.0}, {10.0, 1.1}, {std::nan(""), 0.1}, {10.0, std::nan("")}}) {
    EXPECT_THROW(ClockPair(keep, best), std::invalid_argument);
  }
}

TEST(ClockPair, nothing_is_allocated_once_built) {
  ClockPair clocks;
  const std::size_t before = allocations();
  for (int k = 0; k < 3'000; ++k) {  // at ten times the rate, so the room is full too
    const std::int64_t at = kStart + k * 10 * kMs;
    clocks.offer(at, at + 100 * kUs, at + 100 * kUs, at + 200 * kUs);
  }
  EXPECT_EQ(allocations(), before);
}

// The questions --------------------------------------------------------------------------------------

/// The contract's example, byte by byte.
TEST(TimeMessage, is_32_bytes_as_the_contract_has_them) {
  const TimeMessage message{0x01020304, 0x1112131415161718, 0x2122232425262728, 0x3132333435363738};
  const std::array<unsigned, 32> bytes{'X',  'E',  'T',  'M',  0x04, 0x03, 0x02, 0x01, 0x18, 0x17, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11,
                                       0x28, 0x27, 0x26, 0x25, 0x24, 0x23, 0x22, 0x21, 0x38, 0x37, 0x36, 0x35, 0x34, 0x33, 0x32, 0x31};
  auto packed = pack(message);
  for (std::size_t k = 0; k < bytes.size(); ++k) EXPECT_EQ(std::to_integer<unsigned>(packed[k]), bytes[k]) << k;
  EXPECT_EQ(unpack_time(packed), message);
  EXPECT_FALSE(unpack_time(std::span(packed).first(31)));
  std::array<std::byte, 33> longer{};
  std::copy(packed.begin(), packed.end(), longer.begin());
  EXPECT_FALSE(unpack_time(longer));
  for (std::size_t k = 0; k < 4; ++k) {
    auto wrong = packed;
    wrong[k] ^= std::byte{1};
    EXPECT_FALSE(unpack_time(wrong)) << k;
  }
}

TEST(TimeAsker, believes_only_an_answer_to_a_question_of_its_own_once) {
  TimeAsker asker(9);
  const auto reply = [&](std::int64_t now) {
    TimeMessage m = *unpack_time(asker.ask(now));
    m.received = m.answered = now + 2 * kSecond;
    return m;
  };
  const TimeMessage first = reply(kStart), second = reply(kStart + 100 * kMs);
  EXPECT_EQ(first.sequence, 9U);
  EXPECT_FALSE(asker.exchange());
  EXPECT_EQ(second.sequence, 10U);
  const std::int64_t now = kStart + 101 * kMs;
  const auto refused = [&](TimeMessage message) {
    const std::uint64_t before = asker.counts().refused;
    return !asker.answer(pack(message), now) && asker.counts().refused == before + 1;
  };
  TimeMessage wrong = first;
  wrong.sent += 1;
  EXPECT_TRUE(refused(wrong)) << "another program's question";
  EXPECT_FALSE(asker.exchange()) << "none of ours";
  wrong = first;
  wrong.sequence = 11;
  EXPECT_TRUE(refused(wrong)) << "never asked";
  wrong.sequence = first.sequence + 64;
  EXPECT_TRUE(refused(wrong));
  wrong = first;
  wrong.received = 0;
  EXPECT_TRUE(refused(wrong)) << "a question sent back";
  wrong = first;
  wrong.answered = 0;
  EXPECT_TRUE(refused(wrong));
  EXPECT_TRUE(asker.answer(pack(second), now));
  EXPECT_TRUE(asker.answer(pack(first), now)) << "overtaken, but an answer";
  ASSERT_TRUE(asker.exchange());
  const TimeExchange& kept = *asker.exchange();
  EXPECT_EQ(std::tuple(kept.sequence, kept.sent, kept.received, kept.answered, kept.came, kept.offer),
            std::tuple(9U, first.sent, first.received, first.answered, now, ClockPair::Offer::taken));
  EXPECT_TRUE(refused(first)) << "twice";
  EXPECT_FALSE(asker.exchange()) << "kept once";
  const auto bytes = pack(second);
  EXPECT_FALSE(asker.answer(std::span(bytes).first(31), now));
  // The older one is beside its own question's time, or it would look like a quick answer 0.1 s off.
  EXPECT_LE(std::abs(asker.clocks().rig_time(now).ns - now - 2 * kSecond), asker.clocks().rig_time(now).error_ns);
  EXPECT_LT(asker.clocks().rig_time(now).error_ns, 2 * kMs);
  EXPECT_EQ(asker.counts().asked, 2U);
  EXPECT_EQ(asker.counts().answered, 2U);
  EXPECT_EQ(asker.counts().disagreed, 0U);
}

TEST(NewestMap, what_the_reader_holds_is_left_alone) {
  const auto apart_by = [](std::int64_t s) {
    ClockPair clocks;
    clocks.offer(kStart, kStart + s * kSecond, kStart + s * kSecond, kStart);
    return clocks.map();
  };
  NewestMap newest;
  newest.give(apart_by(1));
  const TimeMap& held = newest.take();
  for (std::int64_t s = 2; s <= 5; ++s) {
    newest.give(apart_by(s));
    EXPECT_EQ(held.at(kStart).ns - kStart, kSecond) << "after " << s;
  }
  EXPECT_EQ(newest.take().at(kStart).ns - kStart, 5 * kSecond);
}

TEST(NewestMap, is_the_newest_and_whole_however_the_threads_fall) {
  NewestMap newest;
  EXPECT_FALSE(newest.take().known());
  std::atomic<bool> over{false};
  std::thread giver([&] {
    for (int k = 1; k <= 20'000; ++k) {
      ClockPair clocks;  // apart by k s, all over
      clocks.offer(kStart, kStart + k * kSecond, kStart + k * kSecond, kStart);
      newest.give(clocks.map());
    }
    over = true;
  });
  std::int64_t last = 0;
  while (true) {
    const bool last_turn = over;
    const TimeMap& map = newest.take();
    if (map.known()) {
      const std::int64_t apart = map.at(kStart).ns - kStart;
      EXPECT_EQ(apart % kSecond, 0);
      EXPECT_GE(apart, last);
      last = apart;
    }
    if (last_turn) break;
  }
  giver.join();
  EXPECT_EQ(last, 20'000 * kSecond);
}

/// Times no exchange can have are kept with what was made of them: they may be what is wrong with a session.
TEST(TimeAsker, an_exchange_that_cannot_be_is_still_one) {
  TimeAsker asker(1);
  TimeMessage m = *unpack_time(asker.ask(kStart));
  m.received = 900, m.answered = 800;  // answered before it came
  EXPECT_FALSE(asker.answer(pack(m), kStart + kMs));
  ASSERT_TRUE(asker.exchange());
  EXPECT_EQ(asker.exchange()->offer, ClockPair::Offer::refused);
  EXPECT_EQ(asker.exchange()->received, 900);
}

TEST(RigClock, refuses_an_address_it_cannot_use_and_stops_unheard) {
  EXPECT_THROW(RigClock("127.0.0.1"), std::invalid_argument);
  RigClock clock("127.0.0.1:9");
  clock.stop();
  RigClock asking("127.0.0.1:9");
  asking.start();
  while (asking.counts().asked < 2) std::this_thread::yield();
  EXPECT_FALSE(asking.map().take().known());
}

// A camera's clock -----------------------------------------------------------------------------------

TEST(CameraClock, the_middle_of_the_exposure) {
  EXPECT_EQ(middle_of(1'000'000, 950'000), 1'475'000);
}

/// A camera at 1000 or 500 a second whose images take a least delay of its own and a random rest.
struct Camera1 {
  ImageDelay stated{900 * kUs, 1'100 * kUs};
  std::int64_t quickest = 1'000 * kUs, period = kMs;
  std::uint32_t exposure = 950'000;
  double rate = 60;                            // our clock's, against the camera's
  std::int64_t camera_from = 77 * kSecond;
  std::function<std::int64_t(std::int64_t k)> more = [](std::int64_t) { return 0; };  // later than usual
  std::function<std::int64_t(std::int64_t k)> set = [](std::int64_t) { return 0; };   // the camera's clock moved by
  std::mt19937 random{4};

  std::int64_t ours(std::int64_t k) const { return kStart + k * period + std::llround(ppm(rate) * static_cast<double>(k * period)); }
  std::int64_t camera(std::int64_t k) const { return camera_from + k * period + set(k); }
  void show(CameraClock& clock, std::int64_t k) {
    const double rest = std::exponential_distribution<double>(1 / 80e3)(random);
    clock.image(camera(k), exposure, ours(k) + exposure + quickest + std::llround(rest) + more(k));
  }
  /// How far the middle is off, less its error; nothing if it gives none.
  std::optional<std::int64_t> past(const CameraClock& clock, std::int64_t k) const {
    const auto middle = clock.middle(camera(k), exposure);
    if (!middle) return std::nullopt;
    return std::abs(middle->ns - middle_of(ours(k), exposure)) - middle->error_ns;
  }
};

TEST(CameraClock, the_middle_is_inside_its_error) {
  for (const std::int64_t quickest : {900 * kUs, 1'000 * kUs, 1'100 * kUs}) {  // anywhere in what is stated
    for (const std::int64_t period : {1 * kMs, 2 * kMs}) {
      for (const double rate : {-100.0, 0.0, 60.0, 300.0}) {
        Camera1 camera{.quickest = quickest, .period = period, .exposure = static_cast<std::uint32_t>(period - 50 * kUs), .rate = rate};
        // A tenth of a second now and then in which nothing comes quickly.
        camera.more = [&](std::int64_t k) { return k % 3'000 < 150 ? 2 * kMs : 0; };
        CameraClock clock(camera.stated);
        std::int64_t given = 0, last_error = 0;
        for (std::int64_t k = 0; k < 20'000; ++k) {
          camera.show(clock, k);
          const auto past = camera.past(clock, k);
          if (past) {
            ASSERT_LE(*past, 0) << k << " at " << rate << ", " << quickest;
            last_error = clock.middle(camera.camera(k), camera.exposure)->error_ns;
          }
          given += past.has_value();
        }
        EXPECT_GE(given, 20'000 - kSecond / 2 / period - kSecond / 10 / period - 2) << "from half a second on";
        EXPECT_EQ(clock.started_over(), 0U);
        EXPECT_LT(last_error, 150 * kUs) << "100 us of it are the stated delay's";
        EXPECT_GE(last_error, 100 * kUs);
      }
    }
  }
}

TEST(CameraClock, with_no_delay_stated_it_gives_nothing) {
  Camera1 camera;
  CameraClock clock(std::nullopt);
  for (std::int64_t k = 0; k < 3'000; ++k) camera.show(clock, k);
  EXPECT_FALSE(clock.middle(camera.camera(2'999), camera.exposure));
}

/// Its clock set either way, or a lasting stall of the way here. Noticed within 0.7 s, then nothing for half a second.
TEST(CameraClock, a_camera_whose_clock_is_set_is_noticed) {
  for (const std::int64_t step : {3 * kMs, -3 * kMs, 500 * kUs, -500 * kUs, 3'600 * kSecond, -60 * kSecond}) {
    Camera1 camera;
    camera.set = [&](std::int64_t k) { return k >= 12'345 ? step : 0; };
    CameraClock clock(camera.stated);
    std::int64_t noticed = 0, back = 0;
    for (std::int64_t k = 0; k < 20'000; ++k) {
      camera.show(clock, k);
      const auto past = camera.past(clock, k);
      if (k < 12'345 || noticed) {
        EXPECT_LE(past.value_or(0), 0) << k;
      }
      if (k >= 12'345 && !past && !noticed) noticed = k;
      if (noticed && past && !back) back = k;
    }
    ASSERT_NE(noticed, 0) << step;
    EXPECT_LE(noticed - 12'345, 700) << step;
    EXPECT_LE(back - noticed, 610) << step;
    EXPECT_GE(back - noticed, 500) << step;
    EXPECT_EQ(clock.started_over(), 1U) << step;
  }
}

/// Each time it forgets, the image that made it says why, once: what the files write as `camera_clock_set` (track.cpp).
TEST(CameraClock, says_why_it_forgot_at_the_image_that_made_it) {
  using F = CameraClock::Forgot;
  for (const auto& [step, why] : {std::pair{3 * kMs, F::early}, {-3 * kMs, F::went_back}, {500 * kUs, F::early}, {-500 * kUs, F::late},
                                   {3'600 * kSecond, F::silent}, {-60 * kSecond, F::went_back}}) {
    Camera1 camera;
    camera.set = [&](std::int64_t k) { return k >= 12'345 ? step : 0; };
    CameraClock clock(camera.stated);
    std::vector<std::pair<std::int64_t, F>> said;
    for (std::int64_t k = 0; k < 20'000; ++k) {
      const double rest = std::exponential_distribution<double>(1 / 80e3)(camera.random);
      const F forgot = clock.image(camera.camera(k), camera.exposure, camera.ours(k) + camera.exposure + camera.quickest + std::llround(rest));
      if (forgot != F::nothing) said.push_back({k, forgot});
    }
    ASSERT_EQ(said.size(), 1U) << step;
    EXPECT_EQ(said[0].second, why) << step;
    EXPECT_GE(said[0].first, 12'345) << step;
    EXPECT_LE(said[0].first, 12'345 + 700) << step;
  }
}

TEST(CameraClock, after_a_silence_it_starts_again) {
  Camera1 camera;
  CameraClock clock(camera.stated);
  for (std::int64_t k = 0; k < 5'000; ++k) camera.show(clock, k);
  EXPECT_TRUE(camera.past(clock, 4'999));
  camera.show(clock, 6'990);
  EXPECT_TRUE(camera.past(clock, 6'990)) << "not after 2 s";
  camera.show(clock, 9'000);
  EXPECT_FALSE(camera.past(clock, 9'000));
}

TEST(CameraClock, times_that_are_none_do_nothing) {
  Camera1 camera;
  CameraClock clock(camera.stated);
  for (std::int64_t k = 0; k < 1'000; ++k) camera.show(clock, k);
  constexpr std::int64_t kMost = std::numeric_limits<std::int64_t>::max(), kLeast = std::numeric_limits<std::int64_t>::min();
  for (const auto& [camera_ns, arrived] : {std::pair{kMost, kStart}, {kLeast, kStart}, {kStart, kMost}, {kStart, kLeast}}) {
    clock.image(camera_ns, 950'000, arrived);
  }
  EXPECT_FALSE(clock.middle(kMost, 950'000));
  EXPECT_FALSE(clock.middle(kLeast, 950'000));
  EXPECT_LE(camera.past(clock, 999).value_or(1), 0);
}

// What goes on the cable -----------------------------------------------------------------------------

TEST(Onward, never_goes_back_and_says_how_far_ahead_it_is) {
  Onward onward;
  std::int64_t last = 0, caught_up = 0;
  for (std::int64_t k = 0; k < 100; ++k) {
    const std::int64_t ours = kStart + k * kMs, true_time = 9 * kSecond + k * kMs - (k >= 20 ? 10 * kMs : 0);
    const Onward::Given given = onward.next(ours, true_time);
    EXPECT_FALSE(given.another);
    EXPECT_EQ(given.ns - given.ahead_ns, true_time);
    EXPECT_GE(given.ahead_ns, 0);
    // never bunched up: a speed would look infinite
    if (k > 0) {
      EXPECT_GE(given.ns - last, kMs / 2) << k;
    }
    if (k >= 20 && given.ahead_ns == 0 && !caught_up) caught_up = k;
    last = given.ns;
  }
  EXPECT_EQ(caught_up, 20 + 19);  // at half speed
}

TEST(Onward, another_time_is_said_to_be_one) {
  for (const std::int64_t jump : {kSecond / 2 + 1, -kSecond / 2 - 1, 86'400 * kSecond, -4'000 * kSecond}) {
    Onward onward;
    EXPECT_FALSE(onward.next(kStart, 5'000 * kSecond).another) << "the first is the first";
    EXPECT_FALSE(onward.next(kStart + 10 * kSecond, 5'010 * kSecond).another) << "nothing was sent for 10 s";
    const Onward::Given given = onward.next(kStart + 10 * kSecond, 5'010 * kSecond + jump);
    EXPECT_TRUE(given.another);
    EXPECT_EQ(given.ns, 5'010 * kSecond + jump);
    EXPECT_EQ(given.ahead_ns, 0);
    EXPECT_FALSE(onward.next(kStart + 11 * kSecond, 5'011 * kSecond + jump).another);
  }
  Onward onward;
  onward.next(kStart, 5 * kSecond);
  EXPECT_EQ(onward.next(kStart, 5 * kSecond - kSecond / 2).ahead_ns, kSecond / 2 + 1) << "and 1 ns on";
  EXPECT_EQ(onward.next(kStart - kMs, 4 * kSecond + 6 * kSecond / 10).ns, 5 * kSecond + 2) << "our times out of order";
}

/// No two of a run's times are one: joining refuses the second (`joining.md`).
TEST(Onward, a_time_that_would_stand_still_goes_on_by_1_ns) {
  Onward onward;
  std::int64_t last = onward.next(kStart, 9 * kSecond).ns;
  for (int k = 0; k < 5; ++k) {
    const Onward::Given given = onward.next(kStart, 9 * kSecond);
    EXPECT_EQ(given.ns, last + 1) << k;
    EXPECT_EQ(given.ahead_ns, k + 1);
    last = given.ns;
  }
}

/// At 1000/s, an image 1.2 ms on its way and 0.95 ms of exposure: arrivals, then middles 1.675 ms before them, then an arrival
/// again where a middle is missing. Counted on one kind only, the time would stand still at each change.
TEST(Onward, middles_after_arrivals_are_counted_by_the_arrivals) {
  constexpr std::int64_t kGap = 1'675'000;
  Onward onward;
  std::int64_t last = 0;
  for (std::int64_t k = 0; k < 40; ++k) {
    const std::int64_t arrived = kStart + k * kMs, middle = arrived - kGap;
    const bool exposed = k >= 10 && k != 25;
    const Onward::Given given = onward.next(exposed ? middle : arrived, 9 * kSecond + (exposed ? middle : arrived) - kStart, arrived, exposed);
    EXPECT_FALSE(given.another);
    if (k > 0) {
      EXPECT_GE(given.ns - last, kMs / 2) << k;
    }
    if (k == 20 || k >= 36) {
      EXPECT_EQ(given.ahead_ns, 0) << k << ": caught up at half speed";
    }
    last = given.ns;
  }
}

}  // namespace
}  // namespace xgaze
