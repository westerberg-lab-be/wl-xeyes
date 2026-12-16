// What goes on the cable, and what is counted when it does not.
#include "xeyes/send.hpp"

#include <gtest/gtest.h>

#include <stdexcept>
#include <vector>

#include "allocations.hpp"
#include "socket_pair.hpp"

namespace xeyes {
namespace {

using live::Sample;

live::Message header() {
  live::Message header;
  header.version = {1, 2, 3};
  header.setup = 4;
  header.settings = 5;
  header.run = 6;
  header.rate_hz = 1000;
  header.um_per_px = {30, 31};
  return header;
}

Sample pulse(std::uint64_t count) {
  Sample sample;
  sample.pulse = count;
  sample.mid_ns = static_cast<std::int64_t>(count) * 1000;
  return sample;
}

std::vector<std::uint64_t> pulses(const live::Message& message) {
  std::vector<std::uint64_t> all;
  for (std::size_t n = 0; n < message.count; ++n) all.push_back(message.samples[n].pulse);
  return all;
}

using Pulses = std::vector<std::uint64_t>;

TEST(Sender, EachMessageRepeatsTheSamplesBeforeIt) {
  SocketPair ends;
  Sender sender(ends.give(), header());
  for (std::uint64_t k = 1; k <= 7; ++k) EXPECT_TRUE(sender.send(pulse(k), 900 + static_cast<std::int64_t>(k)));
  const auto first = ends.take();
  ASSERT_TRUE(first);
  EXPECT_EQ(pulses(*first), Pulses{1});
  EXPECT_EQ(first->tracker, live::Tracker::wl_xeyes);
  EXPECT_EQ(first->version, (std::array<std::uint16_t, 3>{1, 2, 3}));
  EXPECT_EQ(first->setup, 4);
  EXPECT_EQ(first->settings, 5U);
  EXPECT_EQ(first->run, 6U);
  EXPECT_EQ(first->rate_hz, 1000);
  EXPECT_EQ(first->um_per_px, (std::array<float, 2>{30, 31}));
  EXPECT_EQ(first->sent_ns, 901);
  for (int k = 2; k < 7; ++k) ends.take();
  const auto last = ends.take();
  ASSERT_TRUE(last);
  EXPECT_EQ(pulses(*last), (Pulses{7, 6, 5, 4, 3}));
  EXPECT_EQ(last->samples[4].mid_ns, 3000);
  EXPECT_EQ(sender.counts().sent, 7U);

  SocketPair others;
  Sender brief(others.give(), header(), 1);
  for (std::uint64_t k = 1; k <= 3; ++k) brief.send(pulse(k), 1);
  others.take(), others.take();
  EXPECT_EQ(pulses(*others.take()), (Pulses{3, 2}));
}

/// One forbidden sample in the list would stop the next four messages too.
TEST(Sender, AForbiddenSampleIsCountedAndStopsOnlyItself) {
  SocketPair ends;
  Sender sender(ends.give(), header());
  EXPECT_TRUE(sender.send(pulse(1), 1));
  Sample forbidden = pulse(2);
  forbidden.left.fine = {1, 1};  // a number beside "no image"
  EXPECT_FALSE(sender.send(forbidden, 1));
  EXPECT_FALSE(sender.send(pulse(1), 1)) << "a pulse that does not rise";
  EXPECT_TRUE(sender.send(pulse(3), 1));
  EXPECT_EQ(pulses(*ends.take()), Pulses{1});
  EXPECT_EQ(pulses(*ends.take()), (Pulses{3, 1}));
  EXPECT_FALSE(ends.take());
  EXPECT_EQ(sender.counts().refused, 2U);
  EXPECT_EQ(sender.counts().sent, 2U);
}

TEST(Sender, AFullSocketIsCountedAndNeverWaitedFor) {
  SocketPair ends;
  Sender sender(ends.give(), header());
  const std::size_t before = allocations();
  std::uint64_t k = 0;
  while (k < 100'000 && sender.send(pulse(k), 1)) ++k;  // nobody reads; a send that waits hangs here
  ASSERT_LT(k, 100'000U);
  EXPECT_FALSE(sender.send(pulse(k + 1), 1));
  EXPECT_EQ(allocations(), before);
  EXPECT_EQ(sender.counts().sent, k);
  EXPECT_EQ(sender.counts().full, 2U);
  EXPECT_EQ(sender.counts().failed, 0U);
  // With room again, what did not go goes along with the next.
  while (ends.take()) {
  }
  EXPECT_TRUE(sender.send(pulse(k + 2), 1));
  EXPECT_EQ(pulses(*ends.take()), (Pulses{k + 2, k + 1, k, k - 1, k - 2}));
}

TEST(Sender, AListenerThatIsGoneIsCounted) {
  SocketPair ends;
  Sender sender(ends.give(), header());
  ends.close();
  EXPECT_FALSE(sender.send(pulse(1), 1));
  EXPECT_EQ(sender.counts().failed, 1U);
  EXPECT_EQ(sender.counts().full, 0U);
}

TEST(Sender, ANewRunLeavesTheOldOnesSamplesBehind) {
  SocketPair ends;
  Sender sender(ends.give(), header());
  sender.send(pulse(900), 1);
  sender.new_run(77);
  EXPECT_TRUE(sender.send(pulse(3), 1)) << "lower than before, and allowed";
  ends.take();
  const auto message = ends.take();
  ASSERT_TRUE(message);
  EXPECT_EQ(message->run, 77U);
  EXPECT_EQ(pulses(*message), Pulses{3});
}

TEST(Sender, NewSettingsComeWithoutSamplesFromBefore) {
  SocketPair ends;
  Sender sender(ends.give(), header());
  sender.send(pulse(1), 1), sender.send(pulse(2), 2);
  sender.new_settings(9);
  EXPECT_TRUE(sender.send(pulse(3), 3));
  ends.take(), ends.take();
  const auto after = ends.take();
  ASSERT_TRUE(after);
  EXPECT_EQ(after->settings, 9U);
  EXPECT_EQ(after->run, 6U);
  EXPECT_EQ(pulses(*after), Pulses{3});
}

TEST(Sender, SendsByUdpToItsAddress) {
  UdpEnd listener;
  for (const std::string host : {"127.0.0.1", "localhost"}) {
    Sender sender(host + ":" + std::to_string(listener.port()), header());
    EXPECT_TRUE(sender.send(pulse(5), 1));
    const auto message = listener.take();
    ASSERT_TRUE(message) << host;
    EXPECT_EQ(pulses(*message), Pulses{5});
  }
}

TEST(Sender, RefusesWhatItCannotUse) {
  for (const std::string address : {"", "127.0.0.1", ":9000", "127.0.0.1:", "127.0.0.1:nine"}) {
    EXPECT_THROW(Sender(address, header()), std::invalid_argument) << address;
  }
  EXPECT_THROW(Sender("127.0.0.1:9000", header(), 5), std::invalid_argument);
  EXPECT_THROW(Sender("127.0.0.1:9000", header(), -1), std::invalid_argument);
  EXPECT_THROW(Sender(-1, header()), std::invalid_argument);
}

}  // namespace
}  // namespace xeyes
