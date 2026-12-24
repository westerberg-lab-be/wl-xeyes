#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "bytes.hpp"
#include "xgaze/camera.hpp"
#include "xgaze/eye_box.hpp"
#include "xgaze/finder.hpp"
#include "xgaze/live.hpp"
#include "xgaze/record.hpp"

/// One row of `live.bin`, and one record of `patches.bin` and of `exchanges.bin`. **The columns are listed once, here**: what writes a
/// row and what describes it in `live.json` walk the same list, so they cannot disagree.
namespace xgaze {

inline constexpr float kNone = live::kNaN;

/// What one eye's image gave, as the file has it: 32-bit, believed or not.
struct FoundRow {
  std::array<float, 2> p1{kNone, kNone};
  float p1_height = kNone, p1_sigma_px = kNone, p1_misfit = kNone;
  std::array<float, 2> p4{kNone, kNone};
  float p4_height = kNone, p4_sigma_px = kNone, p4_misfit = kNone;
  std::array<float, 2> pupil{kNone, kNone};
  std::array<float, 2> axes_px{kNone, kNone};
  float angle_rad = kNone, noise_dn = kNone, lid_upper_mm = kNone, lid_lower_mm = kNone;
  std::uint16_t rays = 0;
};

inline FoundRow as_row(const Found& f) {
  const auto f32 = [](double value) { return static_cast<float>(value); };
  const auto both = [](const std::array<double, 2>& at) { return std::array{static_cast<float>(at[0]), static_cast<float>(at[1])}; };
  FoundRow out;
  out.p1 = both(f.p1), out.p4 = both(f.p4), out.pupil = both(f.pupil), out.axes_px = both(f.axes_px);
  out.p1_height = f32(f.p1_height), out.p1_sigma_px = f32(f.p1_sigma_px), out.p1_misfit = f32(f.p1_misfit);
  out.p4_height = f32(f.p4_height), out.p4_sigma_px = f32(f.p4_sigma_px), out.p4_misfit = f32(f.p4_misfit);
  out.angle_rad = f32(f.angle_rad), out.noise_dn = f32(f.noise_dn);
  out.lid_upper_mm = f32(f.lid_upper_mm), out.lid_lower_mm = f32(f.lid_lower_mm);
  out.rays = static_cast<std::uint16_t>(std::clamp(f.rays_used, 0, 0xFFFF));
  return out;
}

struct EyeRow {
  bool came = false;
  ImageHeader header;
  live::EyeSample sent;  // as built, an eye with no image
  std::array<float, 2> refused_fine{kNone, kNone}, refused_coarse{kNone, kNone};
  FoundRow found;
  live::Mark judged_fine = live::Mark::no_image, judged_coarse = live::Mark::no_image;
  bool blink_padded = false;
};

struct Row {
  std::uint64_t pulse = 0;
  std::int64_t mid_ns = 0, sent_ns = 0;
  std::int64_t mid_pc_ns = 0, sent_pc_ns = 0;
  LabTime lab;
  std::uint32_t mid_error_ns = live::kErrorUnknown, mid_pc_error_ns = live::kErrorUnknown;
  std::uint32_t run = 0, restarts = 0, settings = 0;
  std::uint32_t box_pulse = kBoxPulseUnknown;
  std::uint16_t gap = 0;
  std::int16_t box_apart_100ns = kApartUnknown;
  Sent sent = Sent::none;
  std::uint8_t flags = 0;
  live::Barcode barcode = live::Barcode::unknown;
  std::array<EyeRow, 2> eyes;
};

struct Column {
  std::string_view name;
  std::string_view unit;   // "" for a count or a code
  std::string_view clock;  // of a time: rig, pc, lab or camera
  std::string_view means;
};

template <class Visit>
void eye_columns(Visit&& visit, std::string_view eye, const EyeRow& e) {
  const auto one = [&](Column column, const auto& value) { visit(eye, column, value); };
  const auto flag = [](bool is) { return static_cast<std::uint8_t>(is); };
  one({"frame", "", "", "the camera's frame number as its back end gives it, if an image came"}, e.header.frame);
  one({"camera_ns", "ns", "camera", "start of the exposure, whatever the camera's stamp marks (camera_read.time_stamp)"}, e.header.camera_ns);
  one({"arrived_ns", "ns", "pc", "when the image arrived; 0 not known"}, e.header.arrived_ns);
  one({"exposure_ns", "ns", "", "how long the exposure was"}, e.header.exposure_ns);
  one({"fine_x", "px", "", "P1 - P4 as sent: a number only where fine_mark is good"}, e.sent.fine[0]);
  one({"fine_y", "px", "", "P1 - P4 as sent, down"}, e.sent.fine[1]);
  one({"coarse_x", "px", "", "pupil - P1 as sent: a number only where coarse_mark is good"}, e.sent.coarse[0]);
  one({"coarse_y", "px", "", "pupil - P1 as sent, down"}, e.sent.coarse[1]);
  one({"fine_confidence", "", "", "0 to 1, as sent"}, e.sent.fine_confidence);
  one({"coarse_confidence", "", "", "0 to 1, as sent"}, e.sent.coarse_confidence);
  one({"pupil_mm", "mm", "", "the pupil's long axis, as sent"}, e.sent.pupil_mm);
  one({"lid_upper_mm", "mm", "", "upper lid from the pupil's center, up positive, as sent"}, e.sent.lid_upper_mm);
  one({"lid_lower_mm", "mm", "", "lower lid from the pupil's center, up positive, as sent"}, e.sent.lid_lower_mm);
  one({"torsion_deg", "deg", "", "not measured yet: NaN"}, e.sent.torsion_deg);
  one({"p1_x", "px", "", "P1 as sent"}, e.sent.p1[0]);
  one({"p1_y", "px", "", "P1 as sent, down"}, e.sent.p1[1]);
  one({"refused_fine_x", "px", "", "P1 - P4 as found, only where fine_mark is NOT good: judged_fine_mark says why"},
      e.refused_fine[0]);
  one({"refused_fine_y", "px", "", "the same, down"}, e.refused_fine[1]);
  one({"refused_coarse_x", "px", "", "pupil - P1 as found, only where coarse_mark is NOT good"}, e.refused_coarse[0]);
  one({"refused_coarse_y", "px", "", "the same, down"}, e.refused_coarse[1]);
  one({"found_p1_x", "px", "", "P1 as found, believed or not"}, e.found.p1[0]);
  one({"found_p1_y", "px", "", "P1 as found, believed or not, down"}, e.found.p1[1]);
  one({"found_p1_height", "gray level", "", "its brightest above its background"}, e.found.p1_height);
  one({"found_p1_sigma_px", "px", "", "its width, SD"}, e.found.p1_sigma_px);
  one({"found_p1_misfit", "", "", "what the fit left, in noises"}, e.found.p1_misfit);
  one({"found_p4_x", "px", "", "P4 as found, believed or not"}, e.found.p4[0]);
  one({"found_p4_y", "px", "", "P4 as found, believed or not, down"}, e.found.p4[1]);
  one({"found_p4_height", "gray level", "", "its brightest above its background"}, e.found.p4_height);
  one({"found_p4_sigma_px", "px", "", "its width, SD"}, e.found.p4_sigma_px);
  one({"found_p4_misfit", "", "", "what the fit left, in noises"}, e.found.p4_misfit);
  one({"found_pupil_x", "px", "", "the pupil's center as found, believed or not"}, e.found.pupil[0]);
  one({"found_pupil_y", "px", "", "the pupil's center as found, believed or not, down"}, e.found.pupil[1]);
  one({"found_long_px", "px", "", "the pupil's long axis, its full width"}, e.found.axes_px[0]);
  one({"found_short_px", "px", "", "the pupil's short axis, its full width"}, e.found.axes_px[1]);
  one({"found_angle_rad", "rad", "", "the long axis from the image's x, toward down"}, e.found.angle_rad);
  one({"found_noise_dn", "gray level", "", "the image's noise in the dark pupil, SD"}, e.found.noise_dn);
  one({"found_lid_upper_mm", "mm", "", "upper lid from the pupil's center, as found"}, e.found.lid_upper_mm);
  one({"found_lid_lower_mm", "mm", "", "lower lid from the pupil's center, as found"}, e.found.lid_lower_mm);
  one({"found_rays", "", "", "how many points of the pupil's edge were used"}, e.found.rays);
  one({"came", "", "", "1 if this eye's image of this pulse came"}, flag(e.came));
  one({"fine_mark", "", "", "the live mark of fine, as sent; see marks"}, e.sent.fine_mark);
  one({"coarse_mark", "", "", "the live mark of coarse, as sent; see marks"}, e.sent.coarse_mark);
  one({"judged_fine_mark", "", "", "what the image itself says of fine, though it came late; late: nobody looked"},
      e.judged_fine);
  one({"judged_coarse_mark", "", "", "what the image itself says of coarse, though it came late"}, e.judged_coarse);
  one({"said_by", "", "", "1 measured, 2 inferred"}, e.sent.said_by);
  one({"lamp", "", "", "lamp number"}, e.sent.lamp);
  one({"barcode", "", "", "the barcode line as this camera read it: 0 low, 1 high, 2 unknown"}, e.header.barcode);
  one({"blink_padded", "", "", "1 from blink_pad.before_ms before a judged blink to blink_pad.after_ms after it"},
      flag(e.blink_padded));
  one({"reserved", "", "", "0"}, std::array<std::uint8_t, 1>{});
}

/// Every column in its order, with its value in `row`. Widest first in each part, so each lies on its own width.
template <class Visit>
void columns(Visit&& visit, const Row& row) {
  const auto one = [&](Column column, const auto& value) { visit(std::string_view(), column, value); };
  one({"pulse", "", "", "the pulse count: one a row, rising by 1 until it starts over"}, row.pulse);
  one({"mid_ns", "ns", "rig", "middle of the exposure, as sent; its arrival where sample_flags has bit 2; 0 without a sample"},
      row.mid_ns);
  one({"sent_ns", "ns", "rig", "when the sample was sent, as it said; 0 without one"}, row.sent_ns);
  one({"mid_pc_ns", "ns", "pc", "middle of the exposure on this PC's clock, by the camera's own; 0 not known"}, row.mid_pc_ns);
  one({"sent_pc_ns", "ns", "pc", "when the sample was sent, on this PC's clock; 0 without one"}, row.sent_pc_ns);
  one({"lab_ns", "ns", "lab", "the moment of mid_ns on the lab's clock; 0 not known"}, row.lab.ns);
  one({"mid_error_ns", "ns", "", "error of mid_ns, plus or minus; 4294967295 unknown"}, row.mid_error_ns);
  one({"mid_pc_error_ns", "ns", "", "error of mid_pc_ns, plus or minus; 4294967295 unknown"}, row.mid_pc_error_ns);
  one({"lab_error_ns", "ns", "", "error of lab_ns, plus or minus: the lab clock's largest, and mid_pc_error_ns unless lab_ns is an arrival; 4294967295 unknown"}, row.lab.error_ns);
  one({"run", "", "", "the run number the samples carried. A new one: the pulse count started over, or the rig's clock was another"},
      row.run);
  one({"restarts", "", "", "how many times the pulse count had started over: with pulse, it names a row"}, row.restarts);
  one({"settings", "", "", "the settings number in use; 0 not stated"}, row.settings);
  one({"box_pulse", "", "", "the eye box's own count of this pulse; 4294967295 not known"}, row.box_pulse);
  one({"gap", "", "", "pulses before this one with no sample, as sent"}, row.gap);
  one({"box_apart_100ns", "100 ns", "box",
       "how long after the left camera's exposure the right one's began, as the eye box saw it; -32768 not known"},
      row.box_apart_100ns);
  one({"sent", "", "", "0 no sample, 1 sent, 2 not taken by the network (the next messages repeat it), 3 refused by the format"},
      row.sent);
  one({"sample_flags", "", "", "as sent. Bit 0: both eyes in step; bit 1: the clock is trusted; bit 2: mid_ns is arrival time"},
      row.flags);
  one({"barcode", "", "", "the barcode line: 0 low, 1 high, 2 unknown or the two cameras differ"}, row.barcode);
  one({"reserved", "", "", "0"}, std::array<std::uint8_t, 5>{});
  eye_columns(visit, "left_", row.eyes[0]);
  eye_columns(visit, "right_", row.eyes[1]);
}

/// One record of `patches.bin`: both eyes' patches of one row. A row with nothing found has none. **Its pixels are `u8` where both
/// cameras send 8 bits, and `u16` where either sends more** (`DeepPatchRow`); the description says which.
template <class Pixel>
struct PatchRowOf {
  std::uint64_t row = 0;
  std::uint64_t pulse = 0;
  std::uint32_t run = 0;
  std::array<Patches, 2> eyes;
};
using PatchRow = PatchRowOf<std::uint8_t>;
using DeepPatchRow = PatchRowOf<std::uint16_t>;

template <class Pixel>
std::array<Pixel, kPatch * kPatch> as_kept(const std::array<std::uint16_t, kPatch * kPatch>& pixels) {
  std::array<Pixel, kPatch * kPatch> out;
  std::transform(pixels.begin(), pixels.end(), out.begin(), [](std::uint16_t value) { return static_cast<Pixel>(value); });
  return out;
}

template <class Visit, class Pixel>
void columns(Visit&& visit, const PatchRowOf<Pixel>& row) {
  const auto one = [&](std::string_view eye, Column column, const auto& value) { visit(eye, column, value); };
  one("", {"row", "", "", "which row of live.bin, from 0"}, row.row);
  one("", {"pulse", "", "", "that row's pulse"}, row.pulse);
  one("", {"run", "", "", "that row's run"}, row.run);
  one("", {"reserved", "", "", "0"}, std::array<std::uint8_t, 4>{});
  for (std::size_t k = 0; k < 2; ++k) {
    const std::string_view eye = k == 0 ? "left_" : "right_";
    one(eye, {"p1_at", "px", "", "column and row in the image of the patch's first pixel; -1 no patch"}, row.eyes[k].p1.at);
    one(eye, {"p4_at", "px", "", "the same, around P4"}, row.eyes[k].p4.at);
  }
  for (std::size_t k = 0; k < 2; ++k) {
    const std::string_view eye = k == 0 ? "left_" : "right_";
    one(eye, {"p1", "gray level", "", "24 rows of 24 pixels around P1 as found"}, as_kept<Pixel>(row.eyes[k].p1.pixels));
    one(eye, {"p4", "gray level", "", "24 rows of 24 pixels around P4 as found"}, as_kept<Pixel>(row.eyes[k].p4.pixels));
  }
}

/// One record of `exchanges.bin`.
struct ExchangeRow {
  TimeExchange is;
};

template <class Visit>
void columns(Visit&& visit, const ExchangeRow& row) {
  const auto one = [&](Column column, const auto& value) { visit(std::string_view(), column, value); };
  one({"asked_ns", "ns", "pc", "when the question left"}, row.is.sent);
  one({"received_ns", "ns", "rig", "when the rig had it"}, row.is.received);
  one({"answered_ns", "ns", "rig", "when the rig's answer left"}, row.is.answered);
  one({"came_ns", "ns", "pc", "when the answer came"}, row.is.came);
  one({"sequence", "", "", "the question's number, rising by 1: one that is missing had no answer"}, row.is.sequence);
  one({"offer", "", "", "0 used, 1 refused: no exchange can have these times, 2 used, and all before it dropped: a clock was set"},
      row.is.offer);
  one({"reserved", "", "", "0"}, std::array<std::uint8_t, 3>{});
}

/// How many bytes a row of any kind takes.
template <class R>
std::size_t bytes_of_row() {
  std::size_t bytes = 0;
  columns([&](std::string_view, const Column&, const auto& value) { bytes += sizeof(value); }, R{});
  return bytes;
}

/// `out` is exactly one row's bytes.
template <class R>
void pack_row(const R& row, std::span<std::byte> out) {
  ByteWriter to(out.data());
  columns([&](std::string_view, const Column&, const auto& value) { to.put(value); }, row);
}

}  // namespace xgaze
