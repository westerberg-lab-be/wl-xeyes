#include "xgaze/live.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <new>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "allocations.hpp"

// What tests/test_live.py cannot see from outside: which C++ name each byte has, what C++'s own `pack`
// refuses, and that neither call allocates. The offsets here are written out from the contract's tables.

namespace {

using namespace xgaze::live;
using Bytes = std::vector<std::byte>;

constexpr float kInf = std::numeric_limits<float>::infinity();

EyeSample good_eye() {
  EyeSample eye;
  eye.fine_mark = eye.coarse_mark = Mark::good;
  eye.fine = {-12.375F, 4.25F};
  eye.coarse = {18.5F, -7.125F};
  eye.fine_confidence = 0.9375F;
  eye.coarse_confidence = 0.875F;
  eye.p1 = {401.625F, 298.75F};
  return eye;
}

Message good(int samples = 1) {
  Message message;
  message.count = static_cast<std::uint8_t>(samples);
  for (int n = 0; n < samples && n < 5; ++n) {
    message.samples[n].pulse = 1000U - n;
    message.samples[n].left = message.samples[n].right = good_eye();
  }
  return message;
}

Bytes packed(const Message& message) {
  Bytes out(kMaxBytes);
  out.resize(pack(message, out));
  return out;
}

template <class T>
Bytes bytes_of(T value) {  // little-endian, by arithmetic
  const auto bits = std::bit_cast<std::conditional_t<
      sizeof(T) == 8, std::uint64_t,
      std::conditional_t<sizeof(T) == 4, std::uint32_t,
                         std::conditional_t<sizeof(T) == 2, std::uint16_t, std::uint8_t>>>>(value);
  Bytes out;
  for (std::size_t n = 0; n < sizeof(T); ++n) out.push_back(static_cast<std::byte>(bits >> (8 * n) & 0xFF));
  return out;
}

struct Field {
  std::string name;
  std::size_t offset;
  Bytes bytes;
  std::function<void(Message&)> set;
};

template <class T, class F>
Field field(std::string name, std::size_t offset, T value, F member) {
  return {std::move(name), offset, bytes_of(value), [=](Message& m) { member(m) = value; }};
}

std::vector<Field> fields() {
  std::vector<Field> all = {
      field("tracker", 7, Tracker::openiris, [](Message& m) -> auto& { return m.tracker; }),
      field("version 0", 8, std::uint16_t{0x0102}, [](Message& m) -> auto& { return m.version[0]; }),
      field("version 1", 10, std::uint16_t{0x0304}, [](Message& m) -> auto& { return m.version[1]; }),
      field("version 2", 12, std::uint16_t{0x0506}, [](Message& m) -> auto& { return m.version[2]; }),
      field("setup", 14, std::uint16_t{0x0708}, [](Message& m) -> auto& { return m.setup; }),
      field("settings", 16, std::uint32_t{0x01020304}, [](Message& m) -> auto& { return m.settings; }),
      field("run", 20, std::uint32_t{0x05060708}, [](Message& m) -> auto& { return m.run; }),
      field("rate_hz", 24, std::uint16_t{0x090A}, [](Message& m) -> auto& { return m.rate_hz; }),
      field("um_per_px left", 28, 30.25F, [](Message& m) -> auto& { return m.um_per_px[0]; }),
      field("um_per_px right", 32, 31.25F, [](Message& m) -> auto& { return m.um_per_px[1]; }),
      field("optical_setup", 36, std::uint32_t{0x0A0B0C0D}, [](Message& m) -> auto& { return m.optical_setup; }),
      field("sent_ns", 40, std::int64_t{-0x0102030405060708}, [](Message& m) -> auto& { return m.sent_ns; }),
      field("pulse", 48, std::uint64_t{0x0102030405060708}, [](Message& m) -> auto& { return m.samples[0].pulse; }),
      field("mid_ns", 56, std::int64_t{-0x1112131415161718}, [](Message& m) -> auto& { return m.samples[0].mid_ns; }),
      field("error_ns", 64, std::uint32_t{0x21222324}, [](Message& m) -> auto& { return m.samples[0].error_ns; }),
      field("gap", 68, std::uint16_t{0x3132}, [](Message& m) -> auto& { return m.samples[0].gap; }),
      field("barcode", 70, Barcode::high, [](Message& m) -> auto& { return m.samples[0].barcode; }),
      field("flags", 71, std::uint8_t{5}, [](Message& m) -> auto& { return m.samples[0].flags; }),
  };
  for (const auto& [side, start, eye] :
       {std::tuple{"left ", std::size_t{72}, &Sample::left}, std::tuple{"right ", std::size_t{128}, &Sample::right}}) {
    const std::string s = side;
    const auto which = eye;
    const auto at = [&](std::string name, std::size_t offset, auto value, auto member) {
      all.push_back(field(s + name, start + offset, value,
                          [=](Message& m) -> auto& { return member(m.samples[0].*which); }));
    };
    at("said_by", 2, SaidBy::inferred, [](EyeSample& e) -> auto& { return e.said_by; });
    at("lamp", 3, std::uint8_t{2}, [](EyeSample& e) -> auto& { return e.lamp; });
    at("fine x", 4, 1.5F, [](EyeSample& e) -> auto& { return e.fine[0]; });
    at("fine y", 8, 2.5F, [](EyeSample& e) -> auto& { return e.fine[1]; });
    at("coarse x", 12, 3.5F, [](EyeSample& e) -> auto& { return e.coarse[0]; });
    at("coarse y", 16, 4.5F, [](EyeSample& e) -> auto& { return e.coarse[1]; });
    at("fine_confidence", 20, 0.25F, [](EyeSample& e) -> auto& { return e.fine_confidence; });
    at("coarse_confidence", 24, 0.5F, [](EyeSample& e) -> auto& { return e.coarse_confidence; });
    at("pupil_mm", 28, 5.5F, [](EyeSample& e) -> auto& { return e.pupil_mm; });
    at("lid_upper_mm", 32, 6.5F, [](EyeSample& e) -> auto& { return e.lid_upper_mm; });
    at("lid_lower_mm", 36, 7.5F, [](EyeSample& e) -> auto& { return e.lid_lower_mm; });
    at("torsion_deg", 40, 8.5F, [](EyeSample& e) -> auto& { return e.torsion_deg; });
    at("p1 x", 44, 9.5F, [](EyeSample& e) -> auto& { return e.p1[0]; });
    at("p1 y", 48, 10.5F, [](EyeSample& e) -> auto& { return e.p1[1]; });
    at("pulse_mark 1", 52, PulseMark::certain, [](EyeSample& e) -> auto& { return e.pulse_mark; });
    at("pulse_mark 2", 52, PulseMark::not_certain, [](EyeSample& e) -> auto& { return e.pulse_mark; });
  }
  return all;
}

TEST(Live, EachNameSitsAtItsDocumentedOffset) {
  const auto before = packed(good());
  ASSERT_EQ(before.size(), 184U);
  EXPECT_EQ(std::memcmp(before.data(), "XEYE\1\0\1", 7), 0);
  for (const auto& f : fields()) {
    SCOPED_TRACE(f.name);
    auto message = good();
    f.set(message);
    const auto after = packed(message);
    ASSERT_EQ(after.size(), 184U);
    auto expected = before;
    std::copy(f.bytes.begin(), f.bytes.end(), expected.begin() + static_cast<std::ptrdiff_t>(f.offset));
    EXPECT_NE(expected, before);
    EXPECT_EQ(after, expected);
    const auto read = unpack(after);
    ASSERT_TRUE(read);
    EXPECT_EQ(packed(*read), after);
  }
}

TEST(Live, ReadsTheMarksAndTheValuesByName) {
  auto message = good(2);
  message.samples[1].right = EyeSample{};
  message.samples[0].left.fine_mark = Mark::p4_lost;
  message.samples[0].left.fine = {kNaN, kNaN};
  message.samples[0].left.fine_confidence = 0;
  const auto data = packed(message);
  ASSERT_EQ(data.size(), 320U);
  EXPECT_EQ(data[72], std::byte{3});
  EXPECT_EQ(data[73], std::byte{0});
  EXPECT_EQ(data[136 + 128], std::byte{7});
  EXPECT_EQ(data[136 + 129], std::byte{7});
  const auto read = unpack(data);
  ASSERT_TRUE(read);
  EXPECT_EQ(read->count, 2);
  EXPECT_EQ(read->samples[0].pulse, 1000U);
  EXPECT_EQ(read->samples[1].pulse, 999U);
  EXPECT_EQ(read->samples[0].left.fine_mark, Mark::p4_lost);
  EXPECT_TRUE(std::isnan(read->samples[0].left.fine[0]));
  EXPECT_EQ(read->samples[0].left.coarse, (std::array{18.5F, -7.125F}));
  EXPECT_EQ(read->samples[0].right.p1, (std::array{401.625F, 298.75F}));
  EXPECT_EQ(read->samples[1].right.coarse_mark, Mark::no_image);
}

TEST(Live, PackRefusesWhatTheFormatForbidsAndWritesNothing) {
  const auto left = [](auto change) {
    return [=](Message& m) { change(m.samples[0].left); };
  };
  const auto whole_eye = [&](Mark mark, auto change) {
    return left([=](EyeSample& e) {
      e = EyeSample{};
      e.fine_mark = e.coarse_mark = mark;
      change(e);
    });
  };
  const auto coarse_good = [](EyeSample& e) {
    e.coarse_mark = Mark::good;
    e.coarse = {1, 2};
    e.coarse_confidence = 1;
  };
  const std::vector<std::pair<std::string, std::function<void(Message&)>>> bad = {
      {"no samples", [](Message& m) { m.count = 0; }},
      {"six samples", [](Message& m) { m.count = 6; }},
      {"oldest first", [](Message& m) { std::swap(m.samples[0], m.samples[1]); }},
      {"one pulse twice", [](Message& m) { m.samples[1].pulse = m.samples[0].pulse; }},
      {"tracker 0", [](Message& m) { m.tracker = Tracker{0}; }},
      {"tracker 3", [](Message& m) { m.tracker = Tracker{3}; }},
      {"um per px 0", [](Message& m) { m.um_per_px[1] = 0; }},
      {"um per px infinite", [](Message& m) { m.um_per_px[0] = kInf; }},
      {"barcode 3", [](Message& m) { m.samples[1].barcode = Barcode{3}; }},
      {"flag bit 3", [](Message& m) { m.samples[0].flags = 8; }},
      {"mark 8", left([](EyeSample& e) { e.fine_mark = Mark{8}; e.fine = {kNaN, kNaN}; e.fine_confidence = 0; })},
      {"said by 0", left([](EyeSample& e) { e.said_by = SaidBy{0}; })},
      {"said by 3", left([](EyeSample& e) { e.said_by = SaidBy{3}; })},
      {"lamp 0", left([](EyeSample& e) { e.lamp = 0; })},
      {"P4 lost beside numbers", left([](EyeSample& e) { e.fine_mark = Mark::p4_lost; e.fine_confidence = 0; })},
      {"P4 lost beside x", left([](EyeSample& e) { e.fine_mark = Mark::p4_lost; e.fine[1] = kNaN; e.fine_confidence = 0; })},
      {"P4 lost beside y", left([](EyeSample& e) { e.fine_mark = Mark::p4_lost; e.fine[0] = kNaN; e.fine_confidence = 0; })},
      {"P4 lost, confident", left([](EyeSample& e) { e.fine_mark = Mark::p4_lost; e.fine = {kNaN, kNaN}; })},
      {"pupil lost beside numbers", left([](EyeSample& e) { e.coarse_mark = Mark::pupil_lost; e.coarse_confidence = 0; })},
      {"good with no number", left([](EyeSample& e) { e.fine[1] = kNaN; })},
      {"confidence above 1", left([](EyeSample& e) { e.fine_confidence = 1.5F; })},
      {"confidence below 0", left([](EyeSample& e) { e.coarse_confidence = -0.5F; })},
      {"confidence not a number", left([](EyeSample& e) { e.coarse_confidence = kNaN; })},
      {"pupil infinite", left([](EyeSample& e) { e.pupil_mm = kInf; })},
      {"upper lid infinite", left([](EyeSample& e) { e.lid_upper_mm = kInf; })},
      {"lower lid infinite", left([](EyeSample& e) { e.lid_lower_mm = -kInf; })},
      {"torsion infinite", left([](EyeSample& e) { e.torsion_deg = kInf; })},
      {"P1 infinite", left([](EyeSample& e) { e.p1[1] = kInf; })},
      {"blink, coarse good", whole_eye(Mark::blink, coarse_good)},
      {"P1 lost, coarse good", whole_eye(Mark::p1_lost, coarse_good)},
      {"late, coarse good", whole_eye(Mark::late, coarse_good)},
      {"no image, coarse good", whole_eye(Mark::no_image, coarse_good)},
      {"P1 lost beside P1", whole_eye(Mark::p1_lost, [](EyeSample& e) { e.p1[0] = 4; })},
      {"blink inferred", whole_eye(Mark::blink, [](EyeSample& e) { e.said_by = SaidBy::inferred; })},
      {"pulse mark 3", left([](EyeSample& e) { e.pulse_mark = PulseMark{3}; })},
      {"pulse mark 255", left([](EyeSample& e) { e.pulse_mark = PulseMark{255}; })},
      {"the right eye's pulse mark 3", [](Message& m) { m.samples[1].right.pulse_mark = PulseMark{3}; }},
      {"the right eye too", [](Message& m) { m.samples[0].right.fine[0] = kNaN; }},
      {"the oldest sample too", [](Message& m) { m.samples[1].right.fine[0] = kNaN; }},
  };
  ASSERT_EQ(packed(good(2)).size(), 320U);
  for (const auto& [name, change] : bad) {
    SCOPED_TRACE(name);
    auto message = good(2);
    change(message);
    Bytes out(kMaxBytes, std::byte{0xA5});
    EXPECT_EQ(pack(message, out), 0U);
    EXPECT_TRUE(std::all_of(out.begin(), out.end(), [](std::byte b) { return b == std::byte{0xA5}; }));
  }
}

TEST(Live, PackRefusesABufferTooSmallAndUsesNoMoreThanItNeeds) {
  Bytes small(183, std::byte{0xA5});
  EXPECT_EQ(pack(good(), small), 0U);
  EXPECT_EQ(small, Bytes(183, std::byte{0xA5}));
  EXPECT_EQ(pack(good(), {}), 0U);
  Bytes large(200, std::byte{0xA5});
  EXPECT_EQ(pack(good(), large), 184U);
  EXPECT_TRUE(std::all_of(large.begin() + 184, large.end(), [](std::byte b) { return b == std::byte{0xA5}; }));
}

TEST(Live, UnpackRefusesDamage) {
  const auto five = packed(good(5));
  ASSERT_EQ(five.size(), 728U);
  ASSERT_TRUE(unpack(five));
  for (std::size_t size = 0; size < five.size(); ++size) EXPECT_FALSE(unpack(std::span(five).first(size))) << size;
  auto longer = five;
  longer.push_back(std::byte{0});
  EXPECT_FALSE(unpack(longer));
  const std::pair<std::size_t, int> damage[] = {{0, 'x'}, {3, 'F'}, {4, 2}, {5, 1}, {6, 0}, {6, 4}, {6, 6}, {72, 8}, {129, 8}};
  for (const auto& [at, value] : damage) {
    auto damaged = five;
    damaged[at] = static_cast<std::byte>(value);
    EXPECT_FALSE(unpack(damaged)) << at << " = " << value;
  }
  auto none = Bytes(five.begin(), five.begin() + 48);
  none[6] = std::byte{0};
  EXPECT_FALSE(unpack(none)) << "no samples, and the length agrees";
  auto six = five;
  six.insert(six.end(), five.end() - 136, five.end());
  six[6] = std::byte{6};
  EXPECT_FALSE(unpack(six)) << "six samples, and the length agrees";
}

TEST(Live, UnpackReadsNothingOutsideRandomBytes) {  // the sanitizers are the judge
  std::mt19937 random(1);
  for (int n = 0; n < 10'000; ++n) {
    Bytes data(random() % 800);
    for (auto& b : data) b = static_cast<std::byte>(random());
    if (n % 2 && data.size() >= 7) {
      std::memcpy(data.data(), "XEYE\1\0", 6);
      data[6] = static_cast<std::byte>(random() % 8);
    }
    if (const auto message = unpack(data)) {
      EXPECT_EQ(packed(*message).size(), data.size());
    }
  }
}

TEST(Live, AnyNanIsWrittenAsTheOneNan) {
  auto message = good();
  message.samples[0].left.pupil_mm = std::bit_cast<float>(0xFFC12345U);
  EXPECT_EQ(packed(message), packed(good()));
}

TEST(Live, UnpackIgnoresReservedBytesAndBits) {
  const auto data = packed(good());
  for (const std::size_t at : {26, 27, 125, 126, 127, 181, 182, 183}) {
    auto touched = data;
    touched[at] = std::byte{0xA5};
    const auto read = unpack(touched);
    ASSERT_TRUE(read) << at;
    EXPECT_EQ(packed(*read), data) << at;
  }
  auto touched = data;
  touched[71] = std::byte{0xFA};
  const auto read = unpack(touched);
  ASSERT_TRUE(read);
  EXPECT_EQ(read->samples[0].flags, 2);
}

/// What an eye gets where all is well but for what `change` does.
template <class F>
int said(F change) {
  PulseCauses causes{.box = true, .clock_good = true, .arrival_time = false, .image = true, .in_doubt = false};
  change(causes);
  return static_cast<int>(pulse_mark(causes));
}

TEST(PulseMark, one_eye_in_doubt_gives_2_and_1) {
  EXPECT_EQ(said([](PulseCauses& c) { c.in_doubt = true; }), 2);
  EXPECT_EQ(said([](PulseCauses&) {}), 1);
}

TEST(PulseMark, clock_untrusted_alone_gives_0_0) {
  EXPECT_EQ(said([](PulseCauses& c) { c.clock_good = false; }), 0);
}

TEST(PulseMark, an_arrival_alone_gives_0_0) {
  EXPECT_EQ(said([](PulseCauses& c) { c.arrival_time = true; }), 0);
}

TEST(PulseMark, both_causes_give_0_0) {
  for (const bool doubt : {false, true}) {
    EXPECT_EQ(said([&](PulseCauses& c) { c.clock_good = false, c.in_doubt = doubt; }), 0) << doubt;
    EXPECT_EQ(said([&](PulseCauses& c) { c.arrival_time = true, c.in_doubt = doubt; }), 0) << doubt;
  }
}

TEST(PulseMark, an_eye_without_an_image_gives_0) {
  EXPECT_EQ(said([](PulseCauses& c) { c.image = false; }), 0);
  EXPECT_EQ(said([](PulseCauses& c) { c.image = false, c.in_doubt = true; }), 0);
}

TEST(PulseMark, is_stated_only_where_all_else_is_well) {
  for (int bits = 0; bits < 32; ++bits) {
    const PulseCauses causes{.box = (bits & 1) != 0, .clock_good = (bits & 2) != 0, .arrival_time = (bits & 4) != 0,
                             .image = (bits & 8) != 0, .in_doubt = (bits & 16) != 0};
    // A box, a good clock, no arrival and an image: then the doubt alone decides.
    const int wanted = bits == 0b01011 ? 1 : bits == 0b11011 ? 2 : 0;
    EXPECT_EQ(static_cast<int>(pulse_mark(causes)), wanted) << bits;
  }
}

TEST(PulseMark, a_cause_left_out_never_makes_an_eye_certain) {
  EXPECT_EQ(pulse_mark(PulseCauses{}), PulseMark::not_stated);
  EXPECT_EQ(pulse_mark({.clock_good = true, .arrival_time = false, .image = true, .in_doubt = false}), PulseMark::not_stated) << "box";
  EXPECT_EQ(pulse_mark({.box = true, .arrival_time = false, .image = true, .in_doubt = false}), PulseMark::not_stated) << "clock";
  EXPECT_EQ(pulse_mark({.box = true, .clock_good = true, .image = true, .in_doubt = false}), PulseMark::not_stated) << "arrival";
  EXPECT_EQ(pulse_mark({.box = true, .clock_good = true, .arrival_time = false, .in_doubt = false}), PulseMark::not_stated) << "image";
  EXPECT_EQ(pulse_mark({.box = true, .clock_good = true, .arrival_time = false, .image = true}), PulseMark::not_certain);
  EXPECT_EQ(EyeSample{}.pulse_mark, PulseMark::not_stated);
}

TEST(PulseMark, what_a_reader_does_with_each_value) {
  for (int others = 0; others < 8; ++others) {
    const auto flags = static_cast<std::uint8_t>((others & 1) | (others >> 1) << 2);  // every bit but bit 1
    for (int value = 0; value < 256; ++value) {
      const auto mark = static_cast<PulseMark>(value);
      EXPECT_EQ(use_of(flags | kClockTrusted, mark), Use::use) << value;
      EXPECT_EQ(use_of(flags, mark), value == 1 ? Use::use : value == 2 ? Use::use_marked : Use::do_not_use) << value;
    }
  }
}

TEST(PulseMark, an_unknown_value_counts_as_0) {
  const auto data = packed(good(2));
  for (const std::size_t at : {124U, 180U, 136U + 124U, 136U + 180U}) {
    for (int value = 0; value < 256; ++value) {
      auto told = data;
      told[at] = static_cast<std::byte>(value);
      const auto read = unpack(told);
      ASSERT_TRUE(read) << at << " = " << value;
      const Sample& sample = read->samples[at > 184 ? 1 : 0];
      const EyeSample& eye = at % 136 == 124 ? sample.left : sample.right;
      EXPECT_EQ(static_cast<int>(eye.pulse_mark), value <= 2 ? value : 0) << at;
      EXPECT_EQ(packed(*read), value <= 2 ? told : data) << at << " = " << value;
    }
  }
}

TEST(Allocations, EveryFormIsCounted) {  // Task 5's test of the whole path counts with these too
  constexpr std::align_val_t k64{64};
  const auto before = allocations();
  ::operator delete(::operator new(8));
  ::operator delete[](::operator new[](8));
  ::operator delete(::operator new(8, std::nothrow), std::nothrow);
  ::operator delete[](::operator new[](8, std::nothrow), std::nothrow);
  ::operator delete(::operator new(8, k64), k64);
  ::operator delete[](::operator new[](8, k64), k64);
  ::operator delete(::operator new(8, k64, std::nothrow), k64, std::nothrow);
  ::operator delete[](::operator new[](8, k64, std::nothrow), k64, std::nothrow);
  EXPECT_EQ(allocations(), before + 8);
}

TEST(Live, NeitherPackNorUnpackAllocates) {
  const auto message = good(5);
  auto refused = message;
  refused.samples[4].right.fine[0] = kNaN;
  std::array<std::byte, kMaxBytes> out{};
  const auto before = allocations();
  const auto size = pack(message, out);
  const bool read = unpack(out).has_value();
  const auto nothing = pack(refused, out);
  const bool read_short = unpack(std::span(out).first(100)).has_value();
  const auto after = allocations();
  EXPECT_EQ(after, before);
  EXPECT_EQ(size, 728U);
  EXPECT_TRUE(read);
  EXPECT_EQ(nothing, 0U);
  EXPECT_FALSE(read_short);
}

}  // namespace
