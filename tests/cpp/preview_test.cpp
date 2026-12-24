// The small pictures: what is in them, and that they cost the path nothing.
#include "xgaze/preview.hpp"

#include <gtest/gtest.h>

#include <nlohmann/json.hpp>
#include <zmq.hpp>

#include <atomic>
#include <memory>
#include <string>
#include <thread>

#include "allocations.hpp"
#include "hand_rig.hpp"
#include "plain_eye.hpp"

namespace xgaze {
namespace {

using Json = nlohmann::json;

/// Reads what it has subscribed to, when the test asks it to.
struct Reader {
  zmq::context_t context{1};
  zmq::socket_t socket{context, zmq::socket_type::sub};
  Reader(const Preview& from, std::string_view topic) {
    socket.set(zmq::sockopt::rcvhwm, 1);
    socket.set(zmq::sockopt::rcvbuf, 64 * 1024);
    socket.set(zmq::sockopt::linger, 0);
    socket.connect(from.address());
    socket.set(zmq::sockopt::subscribe, topic);
  }
  std::optional<Json> read(std::chrono::milliseconds wait = 10s, std::string* topic = nullptr) {
    zmq::pollitem_t in{socket, 0, ZMQ_POLLIN, 0};
    if (zmq::poll(&in, 1, wait) == 0) return std::nullopt;
    zmq::message_t of, what;
    EXPECT_TRUE(socket.recv(of) && of.more());
    EXPECT_TRUE(socket.recv(what) && !what.more());
    if (topic) *topic = of.to_string();
    return Json::from_msgpack(what.data<std::uint8_t>(), what.data<std::uint8_t>() + what.size());
  }
};

/// Gives images as a finding thread would, until told to stop.
struct Finding {
  std::atomic<bool> over{false};
  std::atomic<std::uint64_t> pulse{0};
  std::thread thread;
  explicit Finding(Preview& to, Eye whose = Eye::left) : thread([this, &to, whose] {
    const Picture picture = eye();
    Finder finder({}, kWide, kHigh, kUm);
    const Found found = finder.find(picture);
    live::EyeSample said;
    said.fine_mark = live::Mark::p4_lost, said.coarse_mark = live::Mark::good;
    ImageHeader header;
    header.width = kWide, header.height = kHigh, header.eye = whose;
    while (!over) {
      header.pulse = ++pulse, header.arrived_ns = real_clock().now();
      to.seen(header, picture, found, said);
      std::this_thread::sleep_for(1ms);
    }
  }) {}
  ~Finding() {
    over = true;
    thread.join();
  }
};

TEST(Preview, a_small_picture_with_what_was_found_in_that_very_image) {
  Preview preview(at_rate(), {.per_second = 50});
  EXPECT_EQ(preview.address().find("tcp://127.0.0.1:"), 0U) << "this machine alone, unless told otherwise";
  Reader small(preview, "right/small"), full(preview, "right/full"), left(preview, "left/");
  const Finding finding(preview, Eye::right);
  std::string topic;
  const auto one = small.read(10s, &topic);
  ASSERT_TRUE(one);
  EXPECT_EQ(topic, "right/small");
  const Json& said = *one;
  EXPECT_EQ(said["v"], 1);
  EXPECT_EQ(said["eye"], "right");
  EXPECT_EQ(said["shrink"], 4);
  EXPECT_EQ(said["width"], kWide / 4);
  EXPECT_EQ(said["height"], kHigh / 4);
  EXPECT_EQ(said["fine_mark"], 3);
  EXPECT_EQ(said["coarse_mark"], 0);
  EXPECT_GE(said["age_ms"].get<double>(), 0);
  // In the full image's pixels, whatever the picture's size.
  EXPECT_NEAR(said["found"]["p1"][0].get<double>(), 194.6, 0.1);
  EXPECT_NEAR(said["found"]["pupil"][1].get<double>(), 170, 0.5);
  EXPECT_GT(said["found"]["p4_snr"].get<double>(), 20);
  const auto& pixels = said["pixels"].get_binary();
  ASSERT_EQ(pixels.size(), kWide / 4U * (kHigh / 4U));
  const auto mean = [&](int x, int y) { return int{pixels[static_cast<std::size_t>(y * kWide / 4 + x)]}; };
  EXPECT_NEAR(mean(5, 5), 90, 3);
  EXPECT_NEAR(mean(50, 38), 40, 3) << "the pupil";
  // P1, at 194.6 and 197.5: most of the 16 pixels around it are full.
  EXPECT_GT(mean(48, 49), 120);

  const auto whole = full.read();
  ASSERT_TRUE(whole);
  EXPECT_EQ((*whole)["shrink"], 1);
  EXPECT_EQ((*whole)["width"], kWide);
  EXPECT_EQ(Picture((*whole)["pixels"].get_binary()), eye());
  EXPECT_FALSE(left.read(50ms)) << "the left eye sent nothing";
}

TEST(Preview, what_was_not_found_is_null) {
  Preview preview(at_rate(), {.per_second = 100});
  Reader reader(preview, "left/small");
  const Picture dark(kWide * kHigh, 10);
  ImageHeader header;
  header.width = kWide, header.height = kHigh, header.eye = Eye::left;
  std::optional<Json> got;
  for (int k = 0; k < 1'000 && !got; ++k) {
    header.arrived_ns = real_clock().now();
    preview.seen(header, dark, Found{}, live::EyeSample{});
    got = reader.read(10ms);
  }
  ASSERT_TRUE(got);
  for (const char* name : {"pupil", "axes", "p1", "p4", "p4_snr", "p4_width_um"}) EXPECT_TRUE((*got)["found"][name].is_null()) << name;
}

/// A reader that has stopped: the pictures that do not fit on the way to it are dropped, and it is not shown the past for
/// long once it goes on.
TEST(Preview, a_reader_that_stopped_misses_pictures_and_holds_up_nobody) {
  Preview preview(at_rate(), {.per_second = 100});
  Reader stopped(preview, "left/full"), reads(preview, "left/small");
  const Finding finding(preview);
  ASSERT_TRUE(stopped.read());
  std::uint64_t number = 0;
  for (int k = 0; k < 120; ++k) {  // of 136 kB each for the one that stopped
    const auto next = reads.read();
    ASSERT_TRUE(next) << "the other one's pictures go on";
    number = (*next)["number"];
  }
  const std::uint64_t before = finding.pulse;
  EXPECT_TRUE(comes([&] { return finding.pulse > before + 5; }));
  std::uint64_t last = 0, missed = 0, read = 0;
  while (last < number && read < 200) {
    const auto next = stopped.read();
    ASSERT_TRUE(next);
    const std::uint64_t now = (*next)["number"];
    if (last != 0) missed += now - last - 1;
    last = now, ++read;
  }
  EXPECT_GT(missed, 50U);
  EXPECT_LT(read, 60U);
}

/// The path with pictures whose own thread stands still altogether, at its start or while it hands an image on to be
/// collected: every sample is sent all the same, and none is late.
class PicturesStandStill : public ::testing::TestWithParam<bool> {};
TEST_P(PicturesStandStill, pictures_never_slow_the_path) {
  const bool collecting = GetParam();
  constexpr std::uint64_t kImages = 1'000;
  Gate gate;
  std::atomic<bool> holds{false};
  Preview preview(at_rate(), {.per_second = 100, .at_thread_start = [&] {
                                leave_this_thread_out();
                                if (!collecting) holds = true, gate.pass();
                              }});
  const AtTheEnd opened{gate};
  Reader reader(preview, "");
  if (collecting) {
    preview.collect(100, [&](const Taken&) { holds = true, gate.pass(); });  // from the first image on
  } else {
    ASSERT_TRUE(comes([&] { return holds.load(); }));
  }
  // ZeroMQ's own thread asks for memory while the reader connects, and on a busy machine did so after the first image. So nothing starts
  // before it has asked for none for 0.1 s.
  auto asked = allocations();
  auto since = std::chrono::steady_clock::now();
  ASSERT_TRUE(comes([&] {
    if (const auto now = allocations(); now != asked) asked = now, since = std::chrono::steady_clock::now();
    return std::chrono::steady_clock::now() - since > 100ms;
  }));
  SteppedClock clock(1'000'000'000);
  UdpEnd listener;
  const std::vector<Picture> pictures{eye(), eye(203, 168)};
  const auto camera = [&] { return std::make_unique<SimCamera>(at_rate(), pictures, 1000, Faults{.die_at = kImages}, clock); };
  std::atomic<std::size_t> at_first{0};
  Tracker tracker({camera(), {}, {}}, {camera(), {}, {}},
                  std::make_unique<Sender>("127.0.0.1:" + std::to_string(listener.port()), live::Message{}), kRun,
                  {.in_step = true, .clock = clock, .before_finding = [&](Eye, std::uint64_t) {
                     std::size_t none = 0;
                     at_first.compare_exchange_strong(none, allocations());
                   }, .look = [&](const ImageHeader& header, std::span<const std::uint8_t> pixels, const Found& found,
                                  const live::EyeSample& said) { preview.seen(header, pixels, found, said); }});
  tracker.start();
  const bool went_on = comes([&] { return tracker.wait(0ms); });
  gate.open();
  ASSERT_TRUE(went_on) << "somebody waited for the pictures";
  EXPECT_TRUE(holds);
  EXPECT_EQ(allocations(), at_first.load()) << "a picture copied out asks for no memory";
  const auto counts = tracker.counts();
  EXPECT_EQ(counts.eyes[0].late + counts.eyes[1].late + counts.without_sample, 0U);
  EXPECT_EQ(counts.send.sent, kImages);
  EXPECT_GT(preview.passed_over(), 100U) << "dropped";
}
INSTANTIATE_TEST_SUITE_P(Preview, PicturesStandStill, ::testing::Bool());

TEST(Preview, collects_while_somebody_asks_and_no_longer) {
  Preview preview(at_rate(), {.per_second = 1});
  const Finding finding(preview);
  std::atomic<int> got{0};
  std::atomic<bool> whole{true};
  preview.collect(100, [&](const Taken& one) {
    whole = whole && one.pixels == eye() && one.header.pulse > 0 && std::isfinite(one.found.p1[0]);
    ++got;
  });
  EXPECT_TRUE(comes([&] { return got >= 20; })) << "far more than the pictures of one second";
  preview.collect_no_more();
  const int then = got;
  std::this_thread::sleep_for(50ms);
  EXPECT_EQ(got, then);
  EXPECT_TRUE(whole);
}

TEST(Preview, refuses_what_it_cannot_do) {
  EXPECT_THROW(Preview(at_rate(), {.address = "tcp://256.1.1.1:0"}), std::invalid_argument);
  EXPECT_THROW(Preview(at_rate(), {.per_second = 0}), std::invalid_argument);
  EXPECT_THROW(Preview(at_rate(), {.shrink = 0}), std::invalid_argument);
  const Preview first(at_rate(), {});
  EXPECT_THROW(Preview(at_rate(), {.address = first.address()}), std::invalid_argument) << "somebody is there already";
}

}  // namespace
}  // namespace xgaze
