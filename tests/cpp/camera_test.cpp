#include "xgaze/camera.hpp"

#include <gtest/gtest.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "allocations.hpp"

namespace {

using namespace std::chrono_literals;
using namespace xgaze;
using Bytes = std::vector<std::byte>;
using Pixels = std::vector<std::uint8_t>;
namespace fs = std::filesystem;

constexpr std::int64_t kMs = 1'000'000;
constexpr auto kLong = std::chrono::seconds(10);  // a wait no working test sits out

CameraFacts facts(int width = 64, int height = 48) {
  return {"test", width, height, 9, 30, 1000, 0.95, 8, 4.7, 19557, 0.1, 0.2, 35, 25};
}

Pixels picture(std::uint64_t frame, std::size_t size = 64 * 48) {
  Pixels pixels(size);
  for (std::size_t n = 0; n < size; ++n) pixels[n] = static_cast<std::uint8_t>(n + 37 * frame);
  return pixels;
}

std::vector<Pixels> pictures(int count) {
  std::vector<Pixels> all;
  for (int n = 0; n < count; ++n) all.push_back(picture(n));
  return all;
}

ImageHeader header(std::uint64_t frame, int width = 64, int height = 48) {
  return {Eye::right, live::Barcode::high, frame, frame + 5000, static_cast<std::int64_t>(frame) * kMs, 950'000,
          static_cast<std::uint16_t>(width), static_cast<std::uint16_t>(height),
          7'000'000'000 + static_cast<std::int64_t>(frame)};
}

Bytes record(const ImageHeader& h, const Pixels& pixels) {
  Bytes out(kImageHeaderBytes + pixels.size());
  EXPECT_EQ(pack(h, out), kImageHeaderBytes);
  std::memcpy(out.data() + kImageHeaderBytes, pixels.data(), pixels.size());
  return out;
}

Bytes record(std::uint64_t frame) { return record(header(frame), picture(frame)); }

Bytes records(int count) {
  Bytes all;
  for (int n = 0; n < count; ++n) {
    const Bytes one = record(n);
    all.insert(all.end(), one.begin(), one.end());
  }
  return all;
}

/// A folder of its own, short enough for a socket's name, and gone with the test.
class Folder {
 public:
  Folder() {
    std::string name = (fs::temp_directory_path() / "xgaze-XXXXXX").string();
    path_ = mkdtemp(name.data());
  }
  ~Folder() { fs::remove_all(path_); }
  std::string operator/(const std::string& name) const { return (path_ / name).string(); }

 private:
  fs::path path_;
};

void write_file(const std::string& path, const Bytes& bytes) {
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  ASSERT_TRUE(out.good());
}

/// The sending end of a push camera's socket. Nothing here allocates once it is connected.
class Sender {
 public:
  explicit Sender(const std::string& path) : fd_(socket(AF_UNIX, SOCK_STREAM, 0)) {
    sockaddr_un to{};
    to.sun_family = AF_UNIX;
    std::strcpy(to.sun_path, path.c_str());
    connected = connect(fd_, reinterpret_cast<const sockaddr*>(&to), sizeof to) == 0;
  }
  ~Sender() { close(fd_); }

  bool send(const std::byte* at, std::size_t size) {
    while (size > 0) {
      const ssize_t sent = ::send(fd_, at, size, MSG_NOSIGNAL);
      if (sent <= 0) return false;
      at += sent;
      size -= static_cast<std::size_t>(sent);
    }
    return true;
  }
  bool send(const Bytes& bytes) { return send(bytes.data(), bytes.size()); }

  /// The next answer, or nothing: none yet, or the camera is gone.
  std::optional<std::uint64_t> answer(bool wait) {
    std::array<std::uint8_t, 8> bytes;
    const ssize_t got = recv(fd_, bytes.data(), bytes.size(), wait ? MSG_WAITALL : MSG_DONTWAIT);
    if (got != 8) return std::nullopt;
    std::uint64_t frame = 0;
    for (int n = 0; n < 8; ++n) frame |= std::uint64_t{bytes[n]} << (8 * n);
    return frame;
  }

  bool connected;

 private:
  int fd_;
};

template <class T>
const T* as(const Next& next) {
  return std::get_if<T>(&next);
}

/// What `next` said, in words, so a failure reads as one.
std::string said(const Next& next) {
  return std::visit(Answers{[](const Image& image) { return "image " + std::to_string(image.header.frame); },
                            [](const Waited&) { return std::string("waited"); },
                            [](const Broken& broken) { return "broken " + std::to_string(broken.header.frame) + ": " + std::string(broken.why); },
                            [](const Lost& lost) { return "lost: " + std::string(lost.why); },
                            [](const Ended& ended) { return "ended: " + std::string(ended.why); }},
                    next);
}

/// The record of the image `next` gave; a failure if it gave none.
ImageHeader header_of(const Next& next) {
  const auto* image = as<Image>(next);
  EXPECT_NE(image, nullptr) << said(next);
  return image ? image->header : ImageHeader{};
}

std::string error_of(const std::function<void()>& call) {
  try {
    call();
  } catch (const CameraError& e) {
    return e.what();
  }
  return "no error";
}

/// Passing means `text` holds `part`.
testing::AssertionResult holds(const std::string& text, const std::string& part) {
  if (text.find(part) != std::string::npos) return testing::AssertionSuccess();
  return testing::AssertionFailure() << '"' << text << "\" does not say \"" << part << '"';
}

// The record -------------------------------------------------------------------------------------------

/// Written out from the contract's table, a different byte everywhere one can be.
ImageHeader written() {
  ImageHeader h{Eye::right,      live::Barcode::unknown, 0x1112131415161718, 0x2122232425262728, -2,
                0x41424344,      0x5152,                 0x6162,             0x7172737475767778};
  h.bits = 12, h.format = PixelFormat::mono16, h.lines = 0x8182, h.lines_read = 0x9192, h.triggers = 0xA1A2A3A4A5A6A7A8,
  h.gain_mdb = -0x0B0C0D0E;
  return h;
}
const ImageHeader kHeader = written();
constexpr std::array<std::uint8_t, 72> kHeaderBytes{
    'X',  'I',  'M',  'G',  2,    0,    1,    2,     // magic, version, eye, barcode
    0x18, 0x17, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11,  // frame
    0x28, 0x27, 0x26, 0x25, 0x24, 0x23, 0x22, 0x21,  // pulse
    0xFE, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,  // camera_ns
    0x44, 0x43, 0x42, 0x41, 0x52, 0x51, 0x62, 0x61,  // exposure_ns, width, height
    0x78, 0x77, 0x76, 0x75, 0x74, 0x73, 0x72, 0x71,  // arrived_ns
    12,   3,    0x82, 0x81, 0x92, 0x91, 0,    0,     // bits, pixel_format, lines, lines_read, reserved
    0xA8, 0xA7, 0xA6, 0xA5, 0xA4, 0xA3, 0xA2, 0xA1,  // triggers
    0xF2, 0xF2, 0xF3, 0xF4, 0,    0,    0,    0,     // gain_mdb, reserved
};
/// Version 1, as it was written until 2026-12-13: 48 bytes, one byte a pixel.
constexpr std::array<std::uint8_t, 48> kHeaderBytesV1{
    'X',  'I',  'M',  'G',  1,    0,    1,    2,     // magic, version, eye, barcode
    0x18, 0x17, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11,  // frame
    0x28, 0x27, 0x26, 0x25, 0x24, 0x23, 0x22, 0x21,  // pulse
    0xFE, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,  // camera_ns
    0x44, 0x43, 0x42, 0x41, 0x52, 0x51, 0x62, 0x61,  // exposure_ns, width, height
    0x78, 0x77, 0x76, 0x75, 0x74, 0x73, 0x72, 0x71,  // arrived_ns
};

TEST(ImageRecord, EachFieldIsWhereTheContractPutsIt) {
  std::array<std::byte, 72> out;
  ASSERT_EQ(pack(kHeader, out), 72U);
  EXPECT_EQ((std::bit_cast<std::array<std::uint8_t, 72>>(out)), kHeaderBytes);
  EXPECT_EQ(image_header_bytes(out), 72U);
  const auto read = unpack_image_header(out);
  ASSERT_TRUE(read);
  EXPECT_EQ(*read, kHeader);
}

TEST(ImageRecord, AVersionOneRecordStillReads) {
  const auto bytes = std::bit_cast<std::array<std::byte, 48>>(kHeaderBytesV1);
  EXPECT_EQ(image_header_bytes(bytes), 48U);
  const auto read = unpack_image_header(bytes);
  ASSERT_TRUE(read);
  ImageHeader was = kHeader;  // all that version 1 had, and 8 bits with nothing known of the rest
  was.bits = 8, was.format = PixelFormat::mono8, was.lines = was.lines_read = 0, was.triggers = kTriggersUnknown, was.gain_mdb = kGainUnknown;
  EXPECT_EQ(*read, was);
  EXPECT_EQ(pixel_bytes(*read), std::size_t{0x5152} * 0x6162);
}

TEST(ImageRecord, WhatTheContractForbidsIsRefusedBothWays) {
  const auto bytes = std::bit_cast<std::array<std::byte, 72>>(kHeaderBytes);
  EXPECT_FALSE(unpack_image_header(std::span(bytes).first(71)));
  EXPECT_FALSE(unpack_image_header(std::span(bytes).first(47)));
  for (const auto& [at, value] : std::vector<std::pair<int, int>>{{0, 'Y'}, {3, 'H'}, {4, 3}, {4, 0}, {5, 1}, {6, 2}, {6, 255}, {7, 3},
                                                                  {48, 8}, {48, 14}, {49, 4}, {49, 0}}) {
    auto bad = bytes;
    bad[at] = static_cast<std::byte>(value);
    EXPECT_FALSE(unpack_image_header(bad)) << "byte " << at << " as " << value;
  }
  for (const int at : {36, 38}) {  // width, height 0
    auto bad = bytes;
    bad[at] = bad[at + 1] = std::byte{0};
    EXPECT_FALSE(unpack_image_header(bad)) << "byte " << at;
  }

  std::array<std::byte, 72> out{};
  const auto refused = [&](auto change) {
    ImageHeader h = kHeader;
    change(h);
    return pack(h, out) == 0 && out == std::array<std::byte, 72>{};
  };
  EXPECT_TRUE(refused([](ImageHeader& h) { h.eye = Eye::not_stated; }));
  EXPECT_TRUE(refused([](ImageHeader& h) { h.barcode = static_cast<live::Barcode>(3); }));
  EXPECT_TRUE(refused([](ImageHeader& h) { h.width = 0; }));
  EXPECT_TRUE(refused([](ImageHeader& h) { h.height = 0; }));
  EXPECT_TRUE(refused([](ImageHeader& h) { h.bits = 8; }));  // not in 16-bit words
  EXPECT_TRUE(refused([](ImageHeader& h) { h.format = PixelFormat::mono10p; }));  // 12 bits are not 10
  EXPECT_TRUE(refused([](ImageHeader& h) { h.format = static_cast<PixelFormat>(4); }));
  EXPECT_EQ(pack(kHeader, std::span(out).first(71)), 0U);
}

TEST(ImageRecord, EachFormatTakesTheBytesTheContractSays) {
  EXPECT_EQ(pixel_bytes(800, 620, PixelFormat::mono8), 496'000U);
  EXPECT_EQ(pixel_bytes(800, 620, PixelFormat::mono10p), 620'000U);
  EXPECT_EQ(pixel_bytes(800, 620, PixelFormat::mono12p), 744'000U);
  EXPECT_EQ(pixel_bytes(800, 620, PixelFormat::mono16), 992'000U);
  EXPECT_EQ(pixel_bytes(3, 1, PixelFormat::mono10p), 4U);  // 30 bits, and the last byte's two highest are 0
  EXPECT_EQ(pixel_bytes(1, 1, PixelFormat::mono12p), 2U);
  for (const auto& [name, format] : std::vector<std::pair<std::string, PixelFormat>>{
           {"mono8", PixelFormat::mono8}, {"mono10p", PixelFormat::mono10p}, {"mono12p", PixelFormat::mono12p}, {"mono16", PixelFormat::mono16}}) {
    EXPECT_EQ(pixel_format_named(name), format);
    EXPECT_EQ(name_of(format), name);
  }
  EXPECT_FALSE(pixel_format_named("Mono10p"));
}

/// Pixel k's bit j is bit 10k + j of one string, and that string's bit i is bit i % 8 of byte i / 8: written out by hand.
TEST(ImageRecord, TenBitsPackedAsTheContractLaysThemOut) {
  const std::vector<std::uint16_t> values{0x3FF, 0x001, 0x200, 0x155, 0x0AA};
  const std::array<std::uint8_t, 7> bytes{
      0xFF,         // pixel 0's low 8
      0x03 | 0x04,  // pixel 0's 2 high, pixel 1's low 6 (1 at bit 2)
      0x00,         // pixel 1's high 4 and pixel 2's low 4
      0x20 | 0x40,  // pixel 2's high 6 (bit 9 of it at bit 5), pixel 3's low 2 (01 at bits 6, 7)
      0x55,         // pixel 3's high 8: 0x155 >> 2
      0xAA,         // pixel 4's low 8
      0x00};        // its high 2, and 6 bits that are 0
  std::vector<std::uint8_t> out(pixel_bytes(5, 1, PixelFormat::mono10p));
  ASSERT_EQ(out.size(), bytes.size());
  lay_out(values, PixelFormat::mono10p, out);
  EXPECT_EQ(std::vector<std::uint8_t>(bytes.begin(), bytes.end()), out);
  for (std::size_t k = 0; k < values.size(); ++k) EXPECT_EQ(pixel_value(out, PixelFormat::mono10p, k), values[k]) << k;
}

/// Every value of every format, laid out and read back bit for bit; and its highest 8 as the finder sees them.
TEST(ImageRecord, DeeperPixelsComeBackBitForBit) {
  for (const auto& [format, bits] : std::vector<std::pair<PixelFormat, int>>{
           {PixelFormat::mono10p, 10}, {PixelFormat::mono12p, 12}, {PixelFormat::mono16, 10}, {PixelFormat::mono16, 12}, {PixelFormat::mono16, 16}}) {
    const std::uint16_t width = 103, height = 41;  // not a multiple of 2 or 4: the last group is cut
    std::vector<std::uint16_t> values(std::size_t{width} * height);
    for (std::size_t k = 0; k < values.size(); ++k) values[k] = static_cast<std::uint16_t>((k * 2654435761U >> 7) & ((1U << bits) - 1));
    std::vector<std::uint8_t> laid(pixel_bytes(width, height, format));
    lay_out(values, format, laid);
    std::vector<std::uint8_t> eight(values.size());
    to_eight(laid, format, static_cast<std::uint8_t>(bits), eight);
    for (std::size_t k = 0; k < values.size(); ++k) {
      ASSERT_EQ(pixel_value(laid, format, k), values[k]) << name_of(format) << " pixel " << k;
      ASSERT_EQ(eight[k], values[k] >> (bits - 8)) << name_of(format) << " pixel " << k;
    }
  }
}

// All three back ends ----------------------------------------------------------------------------------

/// A back end about to give images 0 to count - 1, and then no more.
class Source {
 public:
  virtual ~Source() = default;
  virtual Camera& camera() = 0;
  virtual void opened() {}  ///< the camera is open: a sender may connect
  virtual void done() {}    ///< all images were taken: bring about the end
  virtual std::string end() = 0;
};

class SimSource : public Source {
 public:
  explicit SimSource(int count) : camera_(facts(), pictures(count), 1000, {}, clock_) {}
  Camera& camera() override { return camera_; }
  void done() override { camera_.stop(); }  // it goes round for as long as it is asked
  std::string end() override { return "ended: stopped"; }

 private:
  SteppedClock clock_;
  SimCamera camera_;
};

class FileSource : public Source {
 public:
  FileSource(int count, bool paced) : camera_(folder_ / "video", paced, facts(), clock_) {
    write_file(folder_ / "video", records(count));
  }
  Camera& camera() override { return camera_; }
  std::string end() override { return "ended: end of file"; }

 private:
  SteppedClock clock_;
  Folder folder_;
  FileCamera camera_;
};

class PushSource : public Source {
 public:
  explicit PushSource(int count) : camera_(folder_ / "eye", facts()) {
    for (int n = 0; n < count; ++n) records_.push_back(record(n));
  }
  ~PushSource() override {
    camera_.stop();  // which is what lets go of a sender still waiting for an answer
    if (sender_.joinable()) sender_.join();
  }
  Camera& camera() override { return camera_; }
  void opened() override {
    if (sender_.joinable()) sender_.join();  // the one before, if this is a second start
    connected_ = false;
    sender_ = std::thread([this] {
      Sender sender(folder_ / "eye");
      connected_ = true;
      for (std::uint64_t n = 0; n < records_.size(); ++n) {
        if (!sender.send(records_[n]) || sender.answer(true) != n) return;
      }
    });
    while (!connected_) std::this_thread::yield();
  }
  std::string end() override { return "ended: the sender closed"; }

 private:
  Folder folder_;
  PushCamera camera_;
  std::vector<Bytes> records_;
  std::atomic<bool> connected_ = false;
  std::thread sender_;
};

using MakeSource = std::unique_ptr<Source> (*)(int count);
struct BackEnd {
  const char* name;
  MakeSource make;
  friend std::ostream& operator<<(std::ostream& out, const BackEnd& b) { return out << b.name; }
};

class EveryBackEnd : public testing::TestWithParam<BackEnd> {
 protected:
  void start(int count) {
    source = GetParam().make(count);
    source->camera().open();
    source->opened();
    source->camera().arm();
  }
  Camera& camera() { return source->camera(); }

  /// Takes images 0 to count - 1, each whole and in its place.
  void take(int count) {
    for (int n = 0; n < count; ++n) {
      const Next next = camera().next(kLong);
      const auto* image = as<Image>(next);
      ASSERT_NE(image, nullptr) << said(next) << " in place of image " << n;
      EXPECT_EQ(image->header.frame, static_cast<std::uint64_t>(n));
      EXPECT_EQ(image->header.width, 64);
      EXPECT_EQ(image->header.height, 48);
      EXPECT_EQ(image->header.exposure_ns, 950'000U);
      EXPECT_EQ(image->header.camera_ns, n * kMs);
      const Pixels wanted = picture(n);
      EXPECT_TRUE(std::equal(image->pixels.begin(), image->pixels.end(), wanted.begin(), wanted.end())) << n;
    }
  }

  std::unique_ptr<Source> source;
};

TEST_P(EveryBackEnd, GivesItsImagesInOrderThenTheEndForGood) {
  start(7);
  take(7);
  source->done();
  for (int n = 0; n < 3; ++n) EXPECT_EQ(said(camera().next(kLong)), source->end());
  camera().stop();
  EXPECT_EQ(said(camera().next(kLong)), "ended: stopped");
}

TEST_P(EveryBackEnd, StopsTwiceAndHasNothingAfter) {
  start(5);
  take(2);
  camera().stop();
  EXPECT_EQ(said(camera().next(kLong)), "ended: stopped");
  camera().stop();
  EXPECT_EQ(said(camera().next(kLong)), "ended: stopped");
}

TEST_P(EveryBackEnd, StartsOverWhenOpenedAgain) {
  start(5);
  take(3);
  camera().stop();
  camera().open();
  EXPECT_EQ(said(camera().next(kLong)), "ended: not armed");
  source->opened();
  camera().arm();
  take(5);
}

TEST_P(EveryBackEnd, IsOpenedThenArmedAndSaysSoOtherwise) {
  source = GetParam().make(1);
  EXPECT_EQ(said(camera().next(kLong)), "ended: not armed");
  EXPECT_TRUE(holds(error_of([&] { camera().arm(); }), "not open"));
  camera().open();
  EXPECT_TRUE(holds(error_of([&] { camera().open(); }), "already open"));
  EXPECT_EQ(said(camera().next(kLong)), "ended: not armed");
  camera().arm();
  EXPECT_TRUE(holds(error_of([&] { camera().arm(); }), "already armed"));
  EXPECT_TRUE(holds(error_of([&] { camera().open(); }), "already open"));
  camera().stop();
  EXPECT_TRUE(holds(error_of([&] { camera().arm(); }), "not open"));
}

TEST_P(EveryBackEnd, SaysItsFactsAndRefusesWhatItCannotSet) {
  source = GetParam().make(1);
  EXPECT_EQ(camera().facts(), facts());
  EXPECT_FALSE(camera().set("no such thing", 1));
  EXPECT_FALSE(camera().set("width_px", 32));
  EXPECT_EQ(camera().facts(), facts());
}

TEST_P(EveryBackEnd, AllocatesNothingAfterArm) {
  source = GetParam().make(200);
  camera().open();
  source->opened();
  camera().arm();
  const std::size_t before = allocations();
  std::size_t images = 0;
  std::size_t bytes = 0;
  while (images < 200) {
    const Next next = camera().next(kLong);
    const auto* image = as<Image>(next);
    if (!image) break;
    ++images;
    bytes += image->pixels.size();
  }
  camera().next(0ns);
  camera().stop();
  EXPECT_EQ(allocations(), before);
  EXPECT_EQ(images, 200U);
  EXPECT_EQ(bytes, 200U * 64 * 48);
}

INSTANTIATE_TEST_SUITE_P(
    Cameras, EveryBackEnd,
    testing::Values(BackEnd{"Simulated", [](int n) -> std::unique_ptr<Source> { return std::make_unique<SimSource>(n); }},
                    BackEnd{"Played", [](int n) -> std::unique_ptr<Source> { return std::make_unique<FileSource>(n, false); }},
                    BackEnd{"PlayedInTime", [](int n) -> std::unique_ptr<Source> { return std::make_unique<FileSource>(n, true); }},
                    BackEnd{"Pushed", [](int n) -> std::unique_ptr<Source> { return std::make_unique<PushSource>(n); }}),
    [](const auto& info) { return info.param.name; });

TEST(Camera, AnImageNoRecordCanCarryIsRefusedAtOnce) {
  const auto make = [](const CameraFacts& f) { return [f] { FileCamera camera("x", false, f); }; };
  EXPECT_EQ(error_of(make(facts())), "no error");
  EXPECT_EQ(error_of(make(facts(65535, 65535))), "no error");
  EXPECT_TRUE(holds(error_of(make(facts(65536, 48))), "65536 x 48"));
  EXPECT_TRUE(holds(error_of(make(facts(64, 65536))), "64 x 65536"));
  EXPECT_TRUE(holds(error_of(make(facts(0, 48))), "0 x 48"));
  EXPECT_TRUE(holds(error_of(make(facts(64, -1))), "64 x -1"));
  CameraFacts ten = facts();
  ten.bits = 10;
  EXPECT_TRUE(holds(error_of(make(ten)), "10 bits"));
}

// The simulated camera ---------------------------------------------------------------------------------

TEST(SimCamera, KeepsItsRate) {
  for (const auto& [rate, period] : {std::pair{1000.0, 1'000'000}, std::pair{500.0, 2'000'000}}) {
    SteppedClock clock(77);
    SimCamera camera(facts(), pictures(3), rate, {}, clock);
    EXPECT_EQ(camera.facts().rate_hz, rate);
    camera.open();
    camera.arm();
    ASSERT_EQ(said(camera.next(0ns)), "image 0");
    for (std::int64_t k = 1; k < 10'000; ++k) {
      ASSERT_EQ(said(camera.next(std::chrono::nanoseconds(period - 1))), "waited") << k;
      ASSERT_EQ(clock.now(), 77 + k * period - 1) << "waited as long as it was told, no more";
      const Next next = camera.next(kLong);
      ASSERT_EQ(said(next), "image " + std::to_string(k));
      ASSERT_EQ(clock.now(), 77 + k * period);
      const ImageHeader& h = as<Image>(next)->header;
      ASSERT_EQ(h.arrived_ns, 77 + k * period);
      ASSERT_EQ(h.camera_ns, k * period);
      ASSERT_EQ(h.pulse, static_cast<std::uint64_t>(k));
    }
  }
}

TEST(SimCamera, GoesRoundItsImagesAndKnowsNoEye) {
  SteppedClock clock;
  SimCamera camera(facts(), pictures(3), 1000, {.drop_every = 5}, clock);
  camera.open();
  camera.arm();
  for (int n = 0; n < 20; ++n) {
    const Next next = camera.next(kLong);
    const auto* image = as<Image>(next);
    ASSERT_NE(image, nullptr);
    EXPECT_EQ(image->pixels[0], picture(image->header.frame % 3)[0]);
    EXPECT_EQ(image->header.eye, Eye::not_stated);
    EXPECT_EQ(image->header.barcode, live::Barcode::unknown);
  }
}

TEST(SimCamera, KeepsImagesForWhoeverIsSlow) {
  SteppedClock clock;
  SimCamera camera(facts(), pictures(3), 1000, {}, clock);
  camera.open();
  camera.arm();
  clock.wait_until(10 * kMs + 1);
  for (int k = 0; k <= 10; ++k) {
    const Next next = camera.next(0ns);
    ASSERT_EQ(said(next), "image " + std::to_string(k));
    EXPECT_EQ(as<Image>(next)->header.arrived_ns, k * kMs) << "when it was ready, not when it was asked for";
  }
  EXPECT_EQ(said(camera.next(0ns)), "waited");
  EXPECT_EQ(said(camera.next(-5ns)), "waited");
  EXPECT_EQ(clock.now(), 10 * kMs + 1);
}

/// Frames that came of the first `asked`, with the time each arrived.
std::vector<std::pair<std::uint64_t, std::int64_t>> run(const Faults& faults, std::uint64_t asked) {
  SteppedClock clock;
  SimCamera camera(facts(), pictures(1), 1000, faults, clock);
  camera.open();
  camera.arm();
  std::vector<std::pair<std::uint64_t, std::int64_t>> came;
  for (;;) {
    const Next next = camera.next(kLong);
    const auto* image = as<Image>(next);
    if (!image || image->header.frame >= asked) return came;
    EXPECT_EQ(image->header.arrived_ns, clock.now());
    came.emplace_back(image->header.frame, image->header.arrived_ns);
  }
}

std::set<std::uint64_t> missing(const Faults& faults, std::uint64_t asked) {
  std::set<std::uint64_t> all;
  for (std::uint64_t k = 0; k < asked; ++k) all.insert(k);
  for (const auto& [frame, at] : run(faults, asked)) all.erase(frame);
  return all;
}

TEST(SimCamera, DropsTheImagesAskedFor) {
  std::set<std::uint64_t> asked;
  for (std::uint64_t k = 99; k < 10'000; k += 100) asked.insert(k);
  EXPECT_EQ(run({.drop_every = 100}, 10'000).size(), 9'900U);
  EXPECT_EQ(missing({.drop_every = 100}, 10'000), asked);
}

TEST(SimCamera, ASeedPicksOneDropInEachGroup) {
  const std::set<std::uint64_t> seven = missing({.drop_every = 100, .rng_seed = 7}, 10'000);
  ASSERT_EQ(seven.size(), 100U);
  std::set<std::uint64_t> groups;
  std::set<std::uint64_t> places;
  for (const std::uint64_t k : seven) {
    groups.insert(k / 100);
    places.insert(k % 100);
    EXPECT_TRUE((Faults{.drop_every = 100, .rng_seed = 7}.drops(k)));
  }
  EXPECT_EQ(groups.size(), 100U) << "one in every hundred, not two in one";
  EXPECT_GT(places.size(), 40U) << "and not always the same one";
  EXPECT_EQ(missing({.drop_every = 100, .rng_seed = 7}, 10'000), seven);
  EXPECT_NE(missing({.drop_every = 100, .rng_seed = 8}, 10'000), seven);
}

TEST(SimCamera, ALateImageHoldsBackThoseBehindIt) {
  // Frames 9, 19, ... 2.5 ms late: the next two wait behind each, and the third is in time again.
  const auto came = run({.late_every = 10, .late_ms = 2.5}, 1000);
  ASSERT_EQ(came.size(), 1000U);
  for (std::int64_t k = 0; k < 1000; ++k) {
    const std::int64_t late = k % 10 == 9 ? k : k > 9 && k % 10 < 2 ? k - k % 10 - 1 : -1;
    const std::int64_t ready = late < 0 ? k * kMs : late * kMs + 2'500'000;
    ASSERT_EQ(came[static_cast<std::size_t>(k)], std::pair(static_cast<std::uint64_t>(k), ready));
  }
}

TEST(SimCamera, ASeedPicksLateAndDroppedApart) {
  const Faults faults{.drop_every = 50, .late_every = 50, .late_ms = 0.5, .rng_seed = 3};
  int late = 0;
  int both = 0;
  for (std::uint64_t k = 0; k < 10'000; ++k) {
    late += faults.delays(k);
    both += faults.delays(k) && faults.drops(k);
  }
  EXPECT_EQ(late, 200);
  EXPECT_LT(both, 20);
  for (const auto& [frame, at] : run(faults, 10'000)) {
    ASSERT_EQ(at, static_cast<std::int64_t>(frame) * kMs + (faults.delays(frame) ? 500'000 : 0)) << frame;
  }
}

/// What a camera with these faults said of its first `asked` frames, by frame: 'i' an image, 'b' a broken one, '-' nothing.
std::string told(const Faults& faults, std::uint64_t asked) {
  SteppedClock clock;
  SimCamera camera(facts(), pictures(1), 1000, faults, clock);
  camera.open();
  camera.arm();
  std::string all(asked, '-');
  for (;;) {
    const Next next = camera.next(kLong);
    const auto* broken = as<Broken>(next);
    const auto* image = as<Image>(next);
    if (!broken && !image) return all;
    const ImageHeader& h = broken ? broken->header : image->header;
    if (h.frame >= asked) return all;
    const auto k = static_cast<std::int64_t>(h.frame);
    // The header its image would have had, at the moment it would have come.
    EXPECT_EQ(h.pulse, h.frame);
    EXPECT_EQ(h.camera_ns, k * kMs);
    EXPECT_EQ(h.arrived_ns, k * kMs + (faults.delays(h.frame) ? std::llround(faults.late_ms * 1e6) : 0)) << k;
    EXPECT_EQ(clock.now(), h.arrived_ns);
    EXPECT_EQ(h.width, 64);
    all[h.frame] = broken ? 'b' : 'i';
  }
}

TEST(SimCamera, BreaksTheImagesAskedForAndGoesOn) {
  EXPECT_EQ(told({.broken_every = 4}, 12), "iiibiiibiiib");
  EXPECT_EQ(told({.broken_every = 1}, 5), "bbbbb") << "every one";
  EXPECT_EQ(told({}, 5), "iiiii");
  SteppedClock clock;
  SimCamera camera(facts(), pictures(3), 1000, {.broken_every = 2}, clock);
  camera.open();
  camera.arm();
  EXPECT_EQ(said(camera.next(kLong)), "image 0");
  EXPECT_EQ(said(camera.next(kLong)), "broken 1: incomplete, as asked");
  const Next next = camera.next(kLong);
  ASSERT_EQ(said(next), "image 2") << "it is not remembered, as the end is";
  EXPECT_EQ(as<Image>(next)->pixels[0], picture(2)[0]);
}

TEST(SimCamera, ASeedPicksBrokenDroppedAndLateApart) {
  const Faults faults{.drop_every = 10, .late_every = 10, .late_ms = 0.5, .broken_every = 10, .rng_seed = 3};
  const std::string all = told(faults, 10'000);
  std::set<std::uint64_t> places;
  std::uint64_t breaks = 0, dropped_too = 0, late_too = 0;
  for (std::uint64_t k = 0; k < 10'000; ++k) {
    ASSERT_EQ(all[k], faults.drops(k) ? '-' : faults.breaks(k) ? 'b' : 'i') << k << ": one that never comes is not broken";
    if (!faults.breaks(k)) continue;
    ++breaks, places.insert(k % 10);
    dropped_too += faults.drops(k), late_too += faults.delays(k);
  }
  EXPECT_EQ(breaks, 1'000U) << "one in every ten";
  EXPECT_EQ(places.size(), 10U) << "and not always the same one";
  EXPECT_GT(dropped_too, 0U);
  EXPECT_LT(dropped_too, 200U) << "by a place of its own";
  EXPECT_GT(late_too, 0U);
  EXPECT_LT(late_too, 200U);
  Faults other = faults;
  other.rng_seed = 4;
  EXPECT_NE(told(other, 10'000), all);
}

TEST(SimCamera, DeathAndTheFreezeGoBeforeABrokenImage) {
  for (const bool dies : {true, false}) {
    Faults faults{.broken_every = 1};
    (dies ? faults.die_at : faults.freeze_at) = 2;
    SteppedClock clock;
    SimCamera camera(facts(), pictures(1), 1000, faults, clock);
    camera.open();
    camera.arm();
    for (int k = 0; k < 2; ++k) EXPECT_TRUE(as<Broken>(camera.next(kLong)));
    EXPECT_EQ(said(camera.next(kLong)), dies ? "lost: died, as asked" : "waited");
  }
}

TEST(SimCamera, DiesWhenAskedAndStaysDead) {
  SteppedClock clock;
  SimCamera camera(facts(), pictures(2), 1000, {.die_at = 4}, clock);
  camera.open();
  camera.arm();
  for (int k = 0; k < 4; ++k) ASSERT_EQ(said(camera.next(kLong)), "image " + std::to_string(k));
  EXPECT_EQ(said(camera.next(1ms - 1ns)), "waited");
  EXPECT_EQ(said(camera.next(kLong)), "lost: died, as asked");
  EXPECT_EQ(clock.now(), 4 * kMs);
  EXPECT_EQ(said(camera.next(kLong)), "lost: died, as asked");
  EXPECT_EQ(clock.now(), 4 * kMs);
  camera.stop();
  EXPECT_EQ(said(camera.next(kLong)), "ended: stopped");
}

TEST(SimCamera, FreezesWhenAskedWithoutAWord) {
  SteppedClock clock;
  SimCamera camera(facts(), pictures(2), 1000, {.freeze_at = 4}, clock);
  camera.open();
  camera.arm();
  for (int k = 0; k < 4; ++k) ASSERT_EQ(said(camera.next(kLong)), "image " + std::to_string(k));
  for (int n = 1; n <= 5; ++n) {
    EXPECT_EQ(said(camera.next(7ms)), "waited");
    EXPECT_EQ(clock.now(), (3 + 7 * n) * kMs);
  }
}

TEST(SimCamera, TheLongestWaitIsNotAWrappedOne) {
  SteppedClock clock(1'000'000);
  SimCamera camera(facts(), pictures(1), 1000, {.freeze_at = 2}, clock);
  camera.open();
  camera.arm();
  EXPECT_EQ(said(camera.next(std::chrono::nanoseconds::max())), "image 0");
  EXPECT_EQ(said(camera.next(std::chrono::nanoseconds::max())), "image 1");
  EXPECT_EQ(said(camera.next(std::chrono::nanoseconds::max())), "waited");
  EXPECT_EQ(clock.now(), std::numeric_limits<std::int64_t>::max());
}

TEST(SimCamera, TakesItsRateAndExposureUntilArmed) {
  SteppedClock clock;
  SimCamera camera(facts(), pictures(1), 1000, {}, clock);
  camera.open();
  EXPECT_TRUE(camera.set("rate_hz", 500));
  EXPECT_TRUE(camera.set("exposure_ms", 1.5));
  for (const double bad : {0.0, -1.0, std::nan(""), HUGE_VAL}) {
    EXPECT_FALSE(camera.set("rate_hz", bad)) << bad;
    EXPECT_FALSE(camera.set("exposure_ms", bad)) << bad;
  }
  EXPECT_FALSE(camera.set("exposure_ms", 5000)) << "past what a record holds";
  EXPECT_EQ(camera.facts().rate_hz, 500);
  EXPECT_EQ(camera.facts().exposure_ms, 1.5);
  camera.arm();
  EXPECT_FALSE(camera.set("rate_hz", 1000));
  camera.next(kLong);
  EXPECT_EQ(header_of(camera.next(kLong)).exposure_ns, 1'500'000U);
  EXPECT_EQ(clock.now(), 2 * kMs);
}

TEST(SimCamera, RefusesWhatItCannotPlay) {
  const auto make = [](std::vector<Pixels> images, double rate, Faults faults) {
    return error_of([&] { SimCamera camera(facts(), std::move(images), rate, faults); });
  };
  EXPECT_EQ(make(pictures(2), 1000, {.drop_every = 2, .late_every = 1, .late_ms = 1}), "no error");
  EXPECT_TRUE(holds(make({}, 1000, {}), "no images"));
  EXPECT_TRUE(holds(make({picture(0), picture(1, 64 * 47)}, 1000, {}), "image 1 has 3008 bytes, not 64 x 48"));
  for (const double rate : {0.0, -1000.0, std::nan(""), HUGE_VAL}) {
    EXPECT_TRUE(holds(make(pictures(1), rate, {}), "rate_hz")) << rate;
  }
  EXPECT_TRUE(holds(make(pictures(1), 1000, {.drop_every = 1}), "drop_every"));
  for (const double late : {-1.0, std::nan(""), HUGE_VAL}) {
    EXPECT_TRUE(holds(make(pictures(1), 1000, {.late_every = 2, .late_ms = late}), "late_ms")) << late;
  }
}

TEST(SimCamera, RunsOnThisPcsClock) {
  SimCamera camera(facts(), pictures(2), 1000);
  camera.open();
  const std::int64_t before = real_clock().now();
  camera.arm();
  for (int k = 0; k < 5; ++k) {
    const Next next = camera.next(kLong);
    ASSERT_EQ(said(next), "image " + std::to_string(k));
    EXPECT_GE(as<Image>(next)->header.arrived_ns, before + k * kMs);
    EXPECT_GE(real_clock().now(), as<Image>(next)->header.arrived_ns) << "never given before it is ready";
  }
}

TEST(SteppedClock, NeverGoesBack) {
  SteppedClock clock(5);
  clock.wait_until(9);
  clock.wait_until(7);
  EXPECT_EQ(clock.now(), 9);
}

// Played from a file -----------------------------------------------------------------------------------

/// Everything `next` says until it is no longer an image, and that it then says the same again.
std::vector<std::string> play(Camera& camera) {
  std::vector<std::string> all;
  camera.open();
  camera.arm();
  for (;;) {
    const Next next = camera.next(kLong);
    all.push_back(said(next));
    if (!as<Image>(next)) break;
  }
  EXPECT_EQ(said(camera.next(kLong)), all.back());
  camera.stop();
  return all;
}

TEST(FileCamera, ACutFileEndsCleanly) {
  const Folder folder;
  const Bytes whole = records(3);
  const std::size_t one = whole.size() / 3;
  FileCamera camera(folder / "video", false, facts());
  for (std::size_t size = 2 * one; size <= whole.size(); ++size) {
    write_file(folder / "video", Bytes(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size)));
    std::vector<std::string> wanted{"image 0", "image 1", "ended: cut short"};
    if (size == 2 * one) wanted.back() = "ended: end of file";
    if (size == whole.size()) wanted = {"image 0", "image 1", "image 2", "ended: end of file"};
    ASSERT_EQ(play(camera), wanted) << size - 2 * one << " bytes of the last record";
  }
}

TEST(FileCamera, DamageEndsItAndIsNeverPlayed) {
  const Folder folder;
  FileCamera camera(folder / "video", false, facts());
  const Bytes whole = records(3);
  for (const auto& [at, value, why] : std::vector<std::tuple<std::size_t, int, std::string>>{
           {0, 'Y', "ended: not an image record"},
           {7, 9, "ended: not an image record"},
           {36, 63, "ended: an image of another size"},
           {38, 47, "ended: an image of another size"}}) {
    Bytes damaged = whole;
    damaged[whole.size() / 3 + at] = static_cast<std::byte>(value);
    write_file(folder / "video", damaged);
    EXPECT_EQ(play(camera), (std::vector<std::string>{"image 0", why})) << "byte " << at;
  }
}

TEST(FileCamera, AFileItCannotPlayIsRefusedWhenOpened) {
  const Folder folder;
  FileCamera camera(folder / "video", false, facts());
  EXPECT_TRUE(holds(error_of([&] { camera.open(); }), folder / "video"));
  fs::create_directory(folder / "video");
  EXPECT_TRUE(holds(error_of([&] { camera.open(); }), "not a file"));
  fs::remove(folder / "video");
  write_file(folder / "video", Bytes(100));
  EXPECT_TRUE(holds(error_of([&] { camera.open(); }), "not an image record"));
  write_file(folder / "video", record(header(0, 32, 96), picture(0)));
  EXPECT_TRUE(holds(error_of([&] { camera.open(); }), "an image of another size: 32 x 96, not 64 x 48"));
  write_file(folder / "video", {});
  EXPECT_EQ(play(camera), std::vector<std::string>{"ended: end of file"}) << "and it opens once the file is right";
}

TEST(FileCamera, PlaysTheRecordsUnchanged) {
  const Folder folder;
  write_file(folder / "video", record(3));
  SteppedClock clock(123);
  FileCamera camera(folder / "video", false, facts(), clock);
  camera.open();
  camera.arm();
  const Next next = camera.next(0ns);
  ASSERT_NE(as<Image>(next), nullptr);
  EXPECT_EQ(as<Image>(next)->header, header(3));
  EXPECT_EQ(clock.now(), 123);
}

/// `by_arrival`: the file says when each image arrived, and the images take their turns by that; the camera's clock, set back
/// before the fourth and forward 7 ms before the fifth, moves nothing. Otherwise the file says no arrival (0), and they go by the
/// camera's clock, whose start over before the fourth counts as no step, and the next as itself.
void each_waits_its_turn(bool by_arrival) {
  const Folder folder;
  Bytes all;
  const std::array<std::int64_t, 5> camera_ns{9'000, 9'000 + 2 * kMs, 9'000 + 5 * kMs, 100, 100 + (by_arrival ? 8 : 1) * kMs};
  const std::array<std::int64_t, 5> ready{50, 50 + 2 * kMs, 50 + 5 * kMs, 50 + 5 * kMs, 50 + 6 * kMs};
  for (std::size_t n = 0; n < 5; ++n) {
    ImageHeader h = header(n);
    h.camera_ns = camera_ns[n];
    h.arrived_ns = by_arrival ? 3'000'000'000 + ready[n] : 0;
    const Bytes one = record(h, picture(n));
    all.insert(all.end(), one.begin(), one.end());
  }
  write_file(folder / "video", all);
  SteppedClock clock(50);
  FileCamera camera(folder / "video", true, facts(), clock);
  camera.open();
  camera.arm();
  for (std::size_t n = 0; n < 5; ++n) {
    if (ready[n] > clock.now()) {
      ASSERT_EQ(said(camera.next(std::chrono::nanoseconds(ready[n] - clock.now() - 1))), "waited") << n;
      ASSERT_EQ(clock.now(), ready[n] - 1);
    }
    const Next next = camera.next(kLong);
    ASSERT_EQ(said(next), "image " + std::to_string(n));
    EXPECT_EQ(clock.now(), ready[n]);
    EXPECT_EQ(as<Image>(next)->header.arrived_ns, ready[n]) << "as if it came now";
    EXPECT_EQ(as<Image>(next)->header.camera_ns, camera_ns[n]);
    EXPECT_EQ(as<Image>(next)->pixels[0], picture(n)[0]);
  }
  // Another file under the same name: its first image is the first, whatever the last one's time was.
  camera.stop();
  write_file(folder / "video", record(9));
  camera.open();
  camera.arm();
  EXPECT_EQ(said(camera.next(0ns)), "image 9");
}

TEST(FileCamera, InTimeEachImageWaitsItsTurn) { each_waits_its_turn(false); }
TEST(FileCamera, InTimeEachImageWaitsItsTurnByWhenItCame) { each_waits_its_turn(true); }

/// Where the file says no arrival and its camera gave no time, nothing says when: that image and the next come at once.
TEST(FileCamera, ATimeThatIsNotKnownSaysNothingOfWhen) {
  for (const std::int64_t none : {kCameraTimeUnknown, kNoCameraTimeFrom, std::numeric_limits<std::int64_t>::max()}) {
    const Folder folder;
    const std::array<std::int64_t, 7> camera_ns{5 * kMs, none, none, -9 * kMs, -7 * kMs, none, 0};
    const std::array<std::int64_t, 7> ready{50, 50, 50, 50, 50 + 2 * kMs, 50 + 2 * kMs, 50 + 2 * kMs};
    Bytes all;
    for (std::size_t n = 0; n < camera_ns.size(); ++n) {
      ImageHeader h = header(n);
      h.camera_ns = camera_ns[n], h.arrived_ns = 0;
      const Bytes one = record(h, picture(n));
      all.insert(all.end(), one.begin(), one.end());
    }
    write_file(folder / "video", all);
    SteppedClock clock(50);
    FileCamera camera(folder / "video", true, facts(), clock);
    camera.open();
    camera.arm();
    for (std::size_t n = 0; n < camera_ns.size(); ++n) {
      const Next next = camera.next(kLong);
      ASSERT_EQ(said(next), "image " + std::to_string(n)) << none;
      EXPECT_EQ(as<Image>(next)->header.arrived_ns, ready[n]) << n << ", " << none;
      EXPECT_EQ(as<Image>(next)->header.camera_ns, camera_ns[n]) << "handed on as it is";
    }
  }
}

TEST(CameraTime, IsKnownWithin73YearsAnd0IsATime) {
  static_assert(knows_time(0) && knows_time(-1) && knows_time(kNoCameraTimeFrom - 1) && knows_time(1 - kNoCameraTimeFrom));
  static_assert(!knows_time(kNoCameraTimeFrom) && !knows_time(-kNoCameraTimeFrom) && !knows_time(kCameraTimeUnknown));
  static_assert(kNoCameraTimeFrom == std::int64_t{1} << 61, "docs/contracts/xeyes-files.md has it so, and is frozen");
  const std::array<std::int64_t, 3> known{0, kNoCameraTimeFrom - 1, 1 - kNoCameraTimeFrom};
  EXPECT_TRUE(std::all_of(known.begin(), known.end(), knows_time));
}

TEST(FileCamera, TimesFarApartWaitAndNeverWrap) {
  const Folder folder;
  ImageHeader first = header(0);
  first.camera_ns = first.arrived_ns = std::numeric_limits<std::int64_t>::min();
  ImageHeader far = header(1);
  far.camera_ns = far.arrived_ns = std::numeric_limits<std::int64_t>::max();
  Bytes all = record(first, picture(0));
  const Bytes second = record(far, picture(1));
  all.insert(all.end(), second.begin(), second.end());
  write_file(folder / "video", all);
  SteppedClock clock(50);
  FileCamera camera(folder / "video", true, facts(), clock);
  camera.open();
  camera.arm();
  EXPECT_EQ(said(camera.next(kLong)), "image 0");
  EXPECT_EQ(said(camera.next(kLong)), "waited");
}

// Pushed -----------------------------------------------------------------------------------------------

class Push : public testing::Test {
 protected:
  void SetUp() override {
    camera.open();
    camera.arm();
    sender.emplace(path);
    ASSERT_TRUE(sender->connected);
  }
  Folder folder;
  const std::string path = folder / "eye";
  PushCamera camera{path, facts()};
  std::optional<Sender> sender;
};

TEST_F(Push, AnImageIsAnsweredOnceItHasBeenUsed) {
  ASSERT_TRUE(sender->send(record(41)));
  ASSERT_EQ(said(camera.next(kLong)), "image 41");
  EXPECT_EQ(sender->answer(false), std::nullopt) << "still in use";
  EXPECT_EQ(said(camera.next(0ns)), "waited");
  EXPECT_EQ(sender->answer(false), 41U);
  EXPECT_EQ(said(camera.next(0ns)), "waited");
  EXPECT_EQ(sender->answer(false), std::nullopt) << "once";
  ImageHeader every_byte = header(0);
  every_byte.frame = 0x0102030405060708;
  ASSERT_TRUE(sender->send(record(every_byte, picture(0))));
  ASSERT_EQ(header_of(camera.next(kLong)), every_byte);
  camera.stop();
  EXPECT_EQ(sender->answer(true), 0x0102030405060708U) << "stopping is the end of its use";
}

TEST_F(Push, AnImageInPiecesIsWaitedForAndComesWhole) {
  const Bytes whole = record(6);
  std::size_t at = 0;
  for (const std::size_t upto : {std::size_t{1}, std::size_t{47}, std::size_t{48}, std::size_t{900}, whole.size() - 1}) {
    ASSERT_TRUE(sender->send(whole.data() + at, upto - at));
    at = upto;
    EXPECT_EQ(said(camera.next(1ms)), "waited") << upto << " bytes";
  }
  ASSERT_TRUE(sender->send(whole.data() + at, 1));
  const Next next = camera.next(kLong);
  ASSERT_EQ(said(next), "image 6");
  EXPECT_EQ(as<Image>(next)->header, header(6));
  const Pixels wanted = picture(6);
  EXPECT_TRUE(std::equal(wanted.begin(), wanted.end(), as<Image>(next)->pixels.begin(), as<Image>(next)->pixels.end()));
}

TEST_F(Push, TwoImagesAtOnceComeOneByOne) {
  ASSERT_TRUE(sender->send(records(2)));
  EXPECT_EQ(said(camera.next(kLong)), "image 0");
  EXPECT_EQ(said(camera.next(kLong)), "image 1");
  EXPECT_EQ(said(camera.next(1ms)), "waited");
}

TEST_F(Push, AnArrivalNobodyStatedIsFilledInAndAStatedOneKept) {
  ImageHeader h = header(0);
  h.arrived_ns = 0;
  const std::int64_t before = real_clock().now();
  ASSERT_TRUE(sender->send(record(h, picture(0))));
  const Next next = camera.next(kLong);
  ASSERT_EQ(said(next), "image 0");
  EXPECT_GE(as<Image>(next)->header.arrived_ns, before);
  EXPECT_LE(as<Image>(next)->header.arrived_ns, real_clock().now());
  ASSERT_TRUE(sender->send(record(1)));
  EXPECT_EQ(header_of(camera.next(kLong)).arrived_ns, 7'000'000'001);
}

TEST_F(Push, ASenderThatLeavesInTheMiddleCutsItShort) {
  Bytes whole = records(2);
  whole.pop_back();
  ASSERT_TRUE(sender->send(whole));
  sender.reset();
  EXPECT_EQ(said(camera.next(kLong)), "image 0");
  EXPECT_EQ(said(camera.next(kLong)), "ended: cut short");
}

TEST_F(Push, ASenderThatLeavesWithoutItsAnswersIsNoFault) {
  ASSERT_TRUE(sender->send(records(1)));
  EXPECT_EQ(said(camera.next(kLong)), "image 0");
  EXPECT_EQ(said(camera.next(0ns)), "waited");  // the answer is on its way, and nobody will read it
  sender.reset();
  EXPECT_EQ(said(camera.next(kLong)), "ended: the sender closed");
}

TEST_F(Push, ASenderThatNeverReadsItsAnswersIsCutOffNotWaitedFor) {
  const Bytes one = record(0);
  std::string last = "image 0";
  for (int n = 0; n < 100'000 && last == "image 0"; ++n) {
    ASSERT_TRUE(sender->send(one));
    last = said(camera.next(kLong));
  }
  EXPECT_EQ(last, "lost: the sender takes no answers");
}

TEST_F(Push, WhatIsNoImageEndsIt) {
  for (const auto& [at, value, why] : std::vector<std::tuple<std::size_t, int, std::string>>{
           {0, 'Y', "ended: not an image record"}, {36, 63, "ended: an image of another size"}}) {
    Bytes bad = record(0);
    bad[at] = static_cast<std::byte>(value);
    ASSERT_TRUE(sender->send(bad));
    EXPECT_EQ(said(camera.next(kLong)), why);
    camera.stop();
    camera.open();
    camera.arm();
    sender.emplace(path);
  }
}

TEST(PushCamera, WaitsForASender) {
  const Folder folder;
  PushCamera camera(folder / "eye", facts());
  camera.open();
  camera.arm();
  EXPECT_EQ(said(camera.next(0ns)), "waited");
  EXPECT_EQ(said(camera.next(1us)), "waited");
}

TEST(PushCamera, LeavesNoSocketBehindAndReplacesADeadOne) {
  const Folder folder;
  const std::string path = folder / "eye";
  {
    PushCamera camera(path, facts());
    camera.open();
    EXPECT_TRUE(fs::is_socket(path));
    camera.stop();
    EXPECT_FALSE(fs::exists(path));
    camera.open();
    PushCamera second(path, facts());
    EXPECT_TRUE(holds(error_of([&] { second.open(); }), "in use"));
  }
  EXPECT_FALSE(fs::exists(path)) << "closed with the camera";

  {  // as a killed program leaves it: the file there, and nobody behind it
    const Descriptor dead(socket(AF_UNIX, SOCK_STREAM, 0));
    sockaddr_un at{};
    at.sun_family = AF_UNIX;
    std::strcpy(at.sun_path, path.c_str());
    ASSERT_EQ(bind(dead.get(), reinterpret_cast<const sockaddr*>(&at), sizeof at), 0);
  }
  ASSERT_TRUE(fs::is_socket(path));
  PushCamera camera(path, facts());
  EXPECT_EQ(error_of([&] { camera.open(); }), "no error");
  EXPECT_TRUE(Sender(path).connected);
}

TEST(PushCamera, NeverTakesTheNameOfAFile) {
  const Folder folder;
  write_file(folder / "eye", Bytes(3));
  {
    PushCamera camera(folder / "eye", facts());
    EXPECT_TRUE(holds(error_of([&] { camera.open(); }), "not a socket"));
  }
  EXPECT_EQ(fs::file_size(folder / "eye"), 3U);
  PushCamera nowhere(folder / "no" + "/eye", facts());
  EXPECT_TRUE(holds(error_of([&] { nowhere.open(); }), "eye"));
  PushCamera longer(folder / std::string(200, 'x'), facts());
  EXPECT_TRUE(holds(error_of([&] { longer.open(); }), "too long"));
}

// The camera files -------------------------------------------------------------------------------------

const std::string kExample = XGAZE_TESTS "/../cameras/example.toml";

std::string text_of(const std::string& path) {
  std::ifstream in(path);
  std::ostringstream text;
  text << in.rdbuf();
  return text.str();
}

/// What `load_camera` says of the example with `old` replaced.
std::string changed(const std::string& old, const std::string& now) {
  const Folder folder;
  std::string text = text_of(kExample);
  const std::size_t at = text.find(old);
  EXPECT_NE(at, std::string::npos) << old;
  text.replace(at, old.size(), now);
  std::ofstream(folder / "camera.toml") << text;
  return error_of([&] { load_camera(folder / "camera.toml"); });
}

TEST(CameraFile, EachNumberLandsInItsPlace) {
  const CameraFacts wanted{"example", 800, 620, 9.0, 30.0, 1000.0, 0.95, 8, 4.7, 19557.0, 0.1, 0.20, 35.0, 25.0};
  EXPECT_EQ(load_camera(kExample), wanted);
}

TEST(CameraFile, AMissingNumberIsAnErrorThatNamesIt) {
  std::istringstream lines(text_of(kExample));
  int names = 0;
  for (std::string line; std::getline(lines, line);) {
    if (line.starts_with("#")) continue;
    const std::string name = line.substr(0, line.find(' '));
    const std::string error = changed("\n" + line, "");
    EXPECT_TRUE(holds(error, "camera.toml: missing: " + name));
    ++names;
  }
  EXPECT_EQ(names, 14);
}

TEST(CameraFile, AWrongValueIsAnErrorThatNamesIt) {
  EXPECT_EQ(changed("rate_hz = 1000.0", "rate_hz = 1000"), "no error") << "a whole number is a number";
  EXPECT_TRUE(holds(changed("bits = 8", "bits = 8\nblack = 3"), "unknown: black"));
  EXPECT_TRUE(holds(changed("width_px = 800", "width_px = 800.5"), "width_px is not a whole number"));
  EXPECT_TRUE(holds(changed("bits = 8", "bits = true"), "bits is not a whole number"));
  EXPECT_TRUE(holds(changed("um_per_px = 30.0", "um_per_px = \"30\""), "um_per_px is not a number"));
  EXPECT_TRUE(holds(changed("um_per_px = 30.0", "um_per_px = true"), "um_per_px is not a number"));
  EXPECT_TRUE(holds(changed("name = \"example\"", "name = 7"), "name is not text"));
  EXPECT_TRUE(holds(changed("height_px = 620", "height_px = 0"), "height_px is not above 0"));
  for (const char* bad : {"0.0", "-4.7", "nan", "inf"}) {
    EXPECT_TRUE(holds(changed("read_noise_e = 4.7", std::string("read_noise_e = ") + bad), "read_noise_e is not above 0"));
  }
}

TEST(CameraFile, AnImagesWayHereIsStatedOnceItIsMeasured) {
  EXPECT_EQ(load_camera(kExample).image_delay, std::nullopt) << "which is not the same as 0";
  const Folder folder;
  std::ofstream(folder / "camera.toml") << text_of(kExample) << "\nimage_delay_ms = [0, 1.15]\n";
  EXPECT_EQ(load_camera(folder / "camera.toml").image_delay, (ImageDelay{0, 1'150'000}));
  for (const char* bad : {"1.1", "[1.1]", "[1, 2, 3]", "[1.2, 1.1]", "[-0.1, 1.1]", "[nan, 1]", "[1, 1000]", "[\"1\", \"2\"]", "[true, 2]"}) {
    EXPECT_TRUE(holds(changed("bits = 8", std::string("bits = 8\nimage_delay_ms = ") + bad), "image_delay_ms is not two numbers of ms")) << bad;
  }
}

/// Set by camera (PI 2026-12-13): 8 bits unless the file says more, and then how they are laid out.
TEST(CameraFile, SaysHowDeepItsPixelsAreAndHowTheyAreLaidOut) {
  EXPECT_EQ(load_camera(kExample).pixel_format, PixelFormat::mono8);
  const Folder folder;
  for (const auto& [bits, name, format] : std::vector<std::tuple<int, std::string, PixelFormat>>{
           {10, "mono10p", PixelFormat::mono10p}, {12, "mono12p", PixelFormat::mono12p}, {10, "mono16", PixelFormat::mono16}, {16, "mono16", PixelFormat::mono16}}) {
    std::string text = text_of(kExample);
    text.replace(text.find("bits = 8"), 8, "bits = " + std::to_string(bits) + "\npixel_format = \"" + name + "\"");
    std::ofstream(folder / "camera.toml") << text;
    const CameraFacts facts = load_camera(folder / "camera.toml");
    EXPECT_EQ(facts.bits, bits);
    EXPECT_EQ(facts.pixel_format, format);
  }
  EXPECT_TRUE(holds(changed("bits = 8", "bits = 10"), "bits")) << "10 bits in one byte each";
  EXPECT_TRUE(holds(changed("bits = 8", "bits = 10\npixel_format = \"mono12p\""), "mono12p"));
  EXPECT_TRUE(holds(changed("bits = 8", "bits = 8\npixel_format = \"Mono10p\""), "pixel_format"));
  EXPECT_TRUE(holds(changed("bits = 8", "bits = 8\npixel_format = 10"), "pixel_format"));
}

/// The simulated camera sends the pictures it was given, drawn in 8 bits, as deep as it is set: each value the highest bits, and
/// the finder, which sees those, sees what it saw at 8.
TEST(SimCamera, SendsEachPixelFormatAndTheFinderSeesTheSamePicture) {
  for (const auto& [bits, format] : std::vector<std::pair<int, PixelFormat>>{
           {8, PixelFormat::mono8}, {10, PixelFormat::mono10p}, {12, PixelFormat::mono12p}, {16, PixelFormat::mono16}}) {
    CameraFacts deep = facts();
    deep.bits = bits, deep.pixel_format = format;
    SteppedClock clock(0);
    SimCamera camera(deep, pictures(3), 1000, {}, clock);
    camera.open();
    camera.arm();
    for (std::uint64_t n = 0; n < 3; ++n) {
      const Next next = camera.next(kLong);
      const auto* image = std::get_if<Image>(&next);
      ASSERT_TRUE(image) << bits;
      EXPECT_EQ(image->header.bits, bits);
      EXPECT_EQ(image->header.format, format);
      EXPECT_NE(image->header.triggers, kTriggersUnknown) << "a simulated camera counts its triggers";
      EXPECT_EQ(image->header.gain_mdb, 0);
      ASSERT_EQ(image->pixels.size(), pixel_bytes(image->header));
      std::vector<std::uint8_t> seen(64 * 48);
      to_eight(image->pixels, format, static_cast<std::uint8_t>(bits), seen);
      EXPECT_EQ(seen, picture(n)) << bits;
    }
  }
}

TEST(CameraFile, AFileThatIsNoTomlIsAnErrorThatSaysWhere) {
  const std::string broken = changed("bits = 8", "bits = = 8");
  EXPECT_TRUE(holds(broken, "camera.toml"));
  EXPECT_TRUE(holds(broken, "line 9"));
  EXPECT_TRUE(holds(error_of([] { load_camera("no/such.toml"); }), "no/such.toml"));
}

}  // namespace
