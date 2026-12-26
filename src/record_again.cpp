// Reading a recording again. In order:
//
//  1. What was recorded is opened for reading, and nothing else ever is. Nobody may be recording it or taking it away meanwhile.
//  2. `improved/<n>.part/` is made, n being the first number never used here. Everything is written in there.
//  3. Each eye, on a thread of its own, goes through its rows in order. An image that the video has is found and judged as
//     `xgaze-track` does it: the same `Finder`, the same `Judge`, every image in order. Where the video has none, the pixels kept
//     around P1 and P4 are put where they were in a drawn picture of the eye, and the same finder reads that (`StandIn`).
//     What neither can say is marked `kNotReadAgain`.
//  4. Every file is compared with the sum taken while it was recorded, as it is read. One that differs ends it without a result.
//  5. The rows and their description are brought to the drive, and only then does the folder get its name, at once. So whatever has the
//     name is whole, and whoever is killed leaves an `<n>.part`, whose number is not used again.
#include "xgaze/record_again.hpp"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#include "bytes.hpp"
#include "held.hpp"
#include "packed.hpp"
#include "record_files.hpp"
#include "record_row.hpp"
#include "setting_names.hpp"
#include "xgaze/finder.hpp"
#include "xgaze/setup.hpp"
#include "xgaze/validity.hpp"
#include "xgaze/version.hpp"

namespace xgaze {
namespace {

namespace fs = std::filesystem;
using live::Mark;

/// Beside the marks 0 to 7 of `live.hpp`, and only in an improved file: the images that were kept do not say.
constexpr auto kNotReadAgain = static_cast<Mark>(8);
enum class Source : std::uint8_t { nothing, video, patches };
constexpr std::array kEyes{"left", "right"};
constexpr std::size_t kRowsAtOnce = 1024, kChunks = 8, kBytesAtOnce = 8 << 20;

[[noreturn]] void no(const std::string& why) { throw RecordError(why); }
[[noreturn]] void no(const std::string& what, int error) { no(what + ": " + std::strerror(error)); }

// What was recorded ------------------------------------------------------------------------------------------------------

Json json_of(const fs::path& path) {
  std::ifstream file(path);
  if (!file) no(path.string() + ": " + std::strerror(errno));
  Json out = Json::parse(file, nullptr, false);
  if (!out.is_object()) no(path.string() + ": damaged");
  return out;
}

std::vector<Json> lines_of(const fs::path& path) {
  std::vector<Json> out;
  std::ifstream file(path);
  for (std::string line; std::getline(file, line);) {
    Json one = Json::parse(line, nullptr, false);
    if (!one.is_discarded()) out.push_back(std::move(one));  // a killed program's last line may be cut
  }
  return out;
}

std::optional<Sum> sum_in(const Json& said) {
  if (!said.is_object() || !said.contains("bytes") || !said.contains("crc32")) return std::nullopt;
  return Sum{said.at("bytes").get<std::uint64_t>(), static_cast<std::uint32_t>(std::stoul(said.at("crc32").get<std::string>().substr(2), nullptr, 16))};
}

Json json_of(const Sum& sum) { return {{"bytes", sum.bytes}, {"crc32", crc_text(sum.crc32)}}; }

void compare(const std::string& name, const Sum& is, const std::optional<Sum>& said) {
  if (said && !(is == *said)) no(name + ": damaged, its bytes are not those that were written");
}

Descriptor open_to_read(const fs::path& path) {
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) no(path.filename().string(), errno);
  return Descriptor(fd);
}

/// Rows in a file, as its JSON says they lie there. Never to be written to.
class Table {
 public:
  Table() = default;
  Table(const fs::path& path, const Json& described, const std::optional<Sum>& said)
      : name_(path.filename().string()), bytes_(described.at("bytes").get<std::size_t>()), columns_(described.at("columns")), about_(described) {
    const Descriptor file = open_to_read(path);
    sum_ = plain_sum(file.get(), nullptr);
    compare(name_, sum_, said);
    if (bytes_ == 0) no(name_ + ": rows of no bytes");
    rows_ = sum_.bytes / bytes_;
    if (sum_.bytes == 0) return;
    void* const at = mmap(nullptr, sum_.bytes, PROT_READ, MAP_PRIVATE, file.get(), 0);
    if (at == MAP_FAILED) no(name_, errno);
    data_ = {static_cast<const std::byte*>(at), sum_.bytes};
  }
  ~Table() {
    if (!data_.empty()) munmap(const_cast<std::byte*>(data_.data()), data_.size());
  }
  Table(const Table&) = delete;
  Table& operator=(const Table&) = delete;

  std::size_t rows() const noexcept { return rows_; }
  std::size_t row_bytes() const noexcept { return bytes_; }
  const Json& columns() const noexcept { return columns_; }
  /// What the recording said of the file.
  const Json& about() const noexcept { return about_; }
  /// A column's type as the file says it: "u8", "f32"...
  std::string type(const std::string& name) const {
    for (const Json& one : columns_) {
      if (one.at("name") == name) return one.at("type").get<std::string>();
    }
    no(name_ + ": no column " + name);
  }
  const Sum& sum() const noexcept { return sum_; }
  std::size_t cut() const noexcept { return sum_.bytes % bytes_; }
  std::span<const std::byte> row(std::size_t n) const noexcept { return data_.subspan(n * bytes_, bytes_); }

  /// Where that column lies in a row, which must have `size` bytes in it.
  std::size_t offset(const std::string& name, std::size_t size) const {
    for (const Json& one : columns_) {
      if (one.at("name") != name) continue;
      std::size_t count = std::stoul(one.at("type").get<std::string>().substr(1)) / 8;
      if (one.contains("shape")) {
        for (const Json& side : one.at("shape")) count *= side.get<std::size_t>();
      }
      const auto at = one.at("offset").get<std::size_t>();
      if (count != size || at + size > bytes_) no(name_ + ": its " + name + " is not what this program knows by that name");
      return at;
    }
    no(name_ + ": no column " + name);
  }

 private:
  std::string name_;
  std::size_t bytes_ = 1, rows_ = 0;
  Json columns_, about_;
  Sum sum_;
  std::span<const std::byte> data_;
};

/// One column of a table.
template <class T>
class In {
 public:
  In(const Table& table, const std::string& name) : table_(table), at_(table.offset(name, sizeof(T))) {}
  T operator()(std::size_t row) const {
    T out;
    ByteReader(table_.row(row).data() + at_).get(out);
    return out;
  }

 private:
  const Table& table_;
  std::size_t at_;
};

/// The columns of one eye that reading again needs.
struct LiveEye {
  explicit LiveEye(const Table& t, const std::string& eye)
      : camera_ns(t, eye + "_camera_ns"), arrived_ns(t, eye + "_arrived_ns"), came(t, eye + "_came"), rays(t, eye + "_found_rays"), p1_x(t, eye + "_found_p1_x"), p1_y(t, eye + "_found_p1_y"),
        p4_x(t, eye + "_found_p4_x"), p4_y(t, eye + "_found_p4_y"), pupil_x(t, eye + "_found_pupil_x"), pupil_y(t, eye + "_found_pupil_y"),
        wide(t, eye + "_found_long_px"), narrow(t, eye + "_found_short_px"), angle(t, eye + "_found_angle_rad"), noise(t, eye + "_found_noise_dn"),
        upper(t, eye + "_found_lid_upper_mm"), lower(t, eye + "_found_lid_lower_mm") {}
  /// What was found live, less the fit of the two reflections.
  Found operator()(std::size_t row) const {
    Found f;
    f.p1 = {p1_x(row), p1_y(row)}, f.p4 = {p4_x(row), p4_y(row)}, f.pupil = {pupil_x(row), pupil_y(row)};
    f.axes_px = {wide(row), narrow(row)}, f.angle_rad = angle(row), f.noise_dn = noise(row), f.rays_used = rays(row);
    f.lid_upper_mm = upper(row), f.lid_lower_mm = lower(row);
    return f;
  }
  In<std::int64_t> camera_ns, arrived_ns;
  In<std::uint8_t> came;
  In<std::uint16_t> rays;
  In<float> p1_x, p1_y, p4_x, p4_y, pupil_x, pupil_y, wide, narrow, angle, noise, upper, lower;
};

/// One eye's patches, **as the finder sees them: the highest 8 bits** of a camera's deeper pixels, as it saw them live. A file keeps
/// them as `u8`, or as `u16` with each eye's bits in its description (`bits`; left out, 8).
struct LivePatches {
  using Eight = std::array<std::uint8_t, kPatch * kPatch>;
  using Deep = std::array<std::uint16_t, kPatch * kPatch>;
  LivePatches(const Table& t, const std::string& eye)
      : row(t, "row"), p1_at(t, eye + "_p1_at"), p4_at(t, eye + "_p4_at"), deep(t.type(eye + "_p1") == "u16") {
    if (deep) {
      deep_p1.emplace(t, eye + "_p1"), deep_p4.emplace(t, eye + "_p4");
      const Json& bits = t.about().contains("bits") ? t.about().at("bits") : Json(nullptr);
      const auto of = bits.is_object() && bits.contains(eye) ? bits.at(eye).get<int>() : 16;
      if (of < 8 || of > 16) no("patches.bin: " + std::to_string(of) + " bits a pixel");
      shift = static_cast<unsigned>(of - 8);
    } else {
      p1.emplace(t, eye + "_p1"), p4.emplace(t, eye + "_p4");
    }
  }
  Patches operator()(std::size_t record) const {
    Patches out{{p1_at(record), {}}, {p4_at(record), {}}};
    if (deep) {
      seen((*deep_p1)(record), out.p1.pixels), seen((*deep_p4)(record), out.p4.pixels);
    } else {
      const Eight one = (*p1)(record), four = (*p4)(record);
      std::copy(one.begin(), one.end(), out.p1.pixels.begin()), std::copy(four.begin(), four.end(), out.p4.pixels.begin());
    }
    return out;
  }
  void seen(const Deep& kept, std::array<std::uint16_t, kPatch * kPatch>& out) const {
    std::transform(kept.begin(), kept.end(), out.begin(), [&](std::uint16_t value) { return static_cast<std::uint16_t>(value >> shift); });
  }
  In<std::uint64_t> row;
  In<std::array<std::int16_t, 2>> p1_at, p4_at;
  bool deep;
  unsigned shift = 0;
  std::optional<In<Eight>> p1, p4;
  std::optional<In<Deep>> deep_p1, deep_p4;
};

// Settings -----------------------------------------------------------------------------------------------------------------

void set(const std::string& name, const Json& to, Settings& find, Limits& judge) {
  const auto known = setting_names(find, judge);
  const auto at = known.find(name);
  const std::size_t count = to.is_array() ? to.size() : 1;
  if (at == known.end() || at->second.size() != count) no("a setting this program does not know: " + name);
  for (std::size_t k = 0; k < count; ++k) {
    const double value = (to.is_array() ? to.at(k) : to).get<double>();
    at->second[k](&value);
  }
}

Json said(Settings find, Limits judge) {
  Json out = Json::object();
  for (const auto& [name, numbers] : setting_names(find, judge)) {
    if (numbers.size() == 1) out[name] = numbers[0](nullptr);
    else for (const Number& number : numbers) out[name].push_back(number(nullptr));
  }
  return out;
}

struct EyeSettings {
  Settings find;
  Limits judge;
};

/// A change of one eye's settings during the recording.
struct Change {
  std::uint32_t number, run;
  std::uint64_t pulse;
  EyeSettings to;
};

// An eye drawn around its patches ----------------------------------------------------------------------------------------------

/// **The very finder reads patches too.** It looks at whole pictures, and from its patches alone it could not say where the pupil is.
/// So the pupil is drawn, dark and plain, where it was found live, and the pixels that were kept are put in their places. A
/// reflection then counts only if every pixel it was fitted to is one that was kept: nothing that was drawn is ever measured.
class StandIn {
 public:
  StandIn(int width, int height, double um_per_px) : wide_(width), high_(height), um_(um_per_px), image_(static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) {}

  /// `live` with P1 and P4 as `finder` finds them in these patches; NaN where they do not say.
  Found read(Finder& finder, bool held, const Settings& settings, Found live, const Patches& patches) {
    const Found was = live;
    clear(live);
    if (!(was.noise_dn > 0) || patches.p1.at[0] < 0 || !paint(settings, was, patches)) return live;
    // The drawn pupil has no noise but rounding, so the reflections are judged by the noise the image had.
    const Found found = finder.find(image_, held, was.noise_dn);
    if (!kept(found.p1, settings.p1_patch_mm, patches.p1)) return live;
    live.p1 = found.p1, live.p1_height = found.p1_height, live.p1_sigma_px = found.p1_sigma_px, live.p1_misfit = found.p1_misfit;
    live.p1_smear_px = found.p1_smear_px;
    // A streak is fitted to a wider patch.
    if (!kept(found.p4, found.p4_smear_px > 0 ? settings.p1_patch_mm : settings.p4_patch_mm, patches.p4)) return live;
    live.p4 = found.p4, live.p4_height = found.p4_height, live.p4_sigma_px = found.p4_sigma_px, live.p4_misfit = found.p4_misfit;
    live.p4_smear_px = found.p4_smear_px, live.p4_stretch_px = found.p4_stretch_px;
    return live;
  }

  static void clear(Found& found) {
    const Found none;
    found.p1 = none.p1, found.p1_height = found.p1_sigma_px = found.p1_misfit = kNotFound;
    found.p4 = none.p4, found.p4_height = found.p4_sigma_px = found.p4_misfit = kNotFound;
    found.p1_smear_px = found.p4_smear_px = found.p4_stretch_px = 0;
  }

 private:
  struct Disc {
    double x, y, wide, narrow, angle;  // half widths
    /// How far outside its edge, in px: to first order, which is enough beside the edge.
    double outside(double px, double py) const {
      const double c = std::cos(angle), s = std::sin(angle);
      const double u = (c * (px - x) + s * (py - y)) / wide, v = (c * (py - y) - s * (px - x)) / narrow;
      const double out = std::hypot(u, v), slope = std::hypot(u / wide, v / narrow);
      return slope > 0 ? (out - 1) * out / slope : -narrow;
    }
  };

  /// Every pixel of the fit's patch, as the finder takes it, lies in the one that was kept.
  bool kept(const std::array<double, 2>& at, double patch_mm, const Patches::One& patch) const {
    if (patch.at[0] < 0 || !std::isfinite(at[0])) return false;
    const double half = std::max(2.0, std::floor((patch_mm * 1000 / um_ - 1) / 2 + 0.5));
    for (int way = 0; way < 2; ++way) {
      const double middle = std::floor(at[static_cast<std::size_t>(way)] + 0.5), first = patch.at[static_cast<std::size_t>(way)];
      if (middle - half < first || middle + half > first + kPatch - 1) return false;
    }
    return true;
  }

  /// Where no pupil was found live: one that the finder will look for this P4 beside this P1 in.
  std::optional<Disc> guessed(const Settings& s, const Found& was) const {
    if (!std::isfinite(was.p1[0])) return std::nullopt;
    const double px = 1000 / um_;
    double x = was.p1[0], y = was.p1[1], reach = 0;
    if (std::isfinite(was.p4[0])) {
      const auto& [a, b, c, d, e, f] = s.p4_model;
      const double right = was.p4[0] - a * px - b * was.p1[0] - c * was.p1[1], down = was.p4[1] - d * px - e * was.p1[0] - f * was.p1[1];
      const double both = (1 - b) * (1 - f) - c * e;
      if (std::abs(both) < 0.1) return std::nullopt;
      x = (right * (1 - f) + c * down) / both, y = ((1 - b) * down + e * right) / both;
      reach = std::hypot(was.p4[0] - x, was.p4[1] - y);
    }
    reach = std::max(reach, std::hypot(was.p1[0] - x, was.p1[1] - y));
    const double half = std::max(2 * px, reach + 0.5 * px);
    return Disc{x, y, half, half, 0};
  }

  bool paint(const Settings& settings, const Found& was, const Patches& patches) {
    std::optional<Disc> disc;
    if (std::isfinite(was.pupil[0])) disc = Disc{was.pupil[0], was.pupil[1], was.axes_px[0] / 2, was.axes_px[1] / 2, was.angle_rad};
    else disc = guessed(settings, was);
    if (!disc) return false;
    // How dark and how bright, from the kept pixels on either side of the edge.
    std::vector<std::uint8_t> in, out;
    for (const Patches::One* patch : {&patches.p1, &patches.p4}) {
      if (patch->at[0] < 0) continue;
      if (patch->at[1] < 0 || patch->at[0] + kPatch > wide_ || patch->at[1] + kPatch > high_) return false;
      for (int k = 0; k < kPatch * kPatch; ++k) {
        const double off = disc->outside(patch->at[0] + k % kPatch, patch->at[1] + k / kPatch);
        if (std::abs(off) > 2) (off < 0 ? in : out).push_back(static_cast<std::uint8_t>(patch->pixels[static_cast<std::size_t>(k)]));
      }
    }
    const auto ranked = [](std::vector<std::uint8_t>& of, std::size_t part) {
      const auto at = of.begin() + static_cast<std::ptrdiff_t>(of.size() / part);
      std::nth_element(of.begin(), at, of.end());
      return static_cast<double>(*at);
    };
    const double dark = in.empty() ? 20 : ranked(in, 4);  // the lowest quarter: the rest has the reflections' own light in it
    const double most = std::min(255, settings.full_dn) - 10.0;
    const double bright = std::clamp(out.size() < 24 ? dark + 60 : ranked(out, 2), dark + 30, std::max(dark + 30, most));
    for (int y = 0; y < high_; ++y) {
      std::uint8_t* row = image_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(wide_);
      for (int x = 0; x < wide_; ++x) row[x] = static_cast<std::uint8_t>(std::lround(dark + (bright - dark) * std::clamp(disc->outside(x, y) + 0.5, 0.0, 1.0)));
    }
    for (const Patches::One* patch : {&patches.p1, &patches.p4}) {
      if (patch->at[0] < 0) continue;
      for (int y = 0; y < kPatch; ++y) {  // 8 bits a pixel by now: `LivePatches`
        std::uint8_t* const to = image_.data() + static_cast<std::size_t>(patch->at[1] + y) * static_cast<std::size_t>(wide_) + patch->at[0];
        for (int x = 0; x < kPatch; ++x) to[x] = static_cast<std::uint8_t>(patch->pixels[static_cast<std::size_t>(y * kPatch + x)]);
      }
    }
    return true;
  }

  const int wide_, high_;
  const double um_;
  std::vector<std::uint8_t> image_;
};

// One eye ---------------------------------------------------------------------------------------------------------------------

struct Read {
  EyeRow eye;
  Source source = Source::nothing;
};
using Chunk = std::vector<Read>;

/// From an eye's thread to the one that writes. Either end may give up, and the other then learns it.
class Chunks {
 public:
  void put(Chunk chunk) {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [&] { return waiting_.size() < kChunks || over_; });
    if (over_) throw Over{};
    waiting_.push_back(std::move(chunk));
    changed_.notify_all();
  }
  /// Nothing, if no more comes.
  std::optional<Chunk> take() {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [&] { return !waiting_.empty() || over_; });
    if (waiting_.empty()) return std::nullopt;
    Chunk out = std::move(waiting_.front());
    waiting_.pop_front();
    changed_.notify_all();
    return out;
  }
  void end() {
    const std::lock_guard lock(mutex_);
    over_ = true;
    changed_.notify_all();
  }
  struct Over {};

 private:
  std::mutex mutex_;
  std::condition_variable changed_;
  std::deque<Chunk> waiting_;
  bool over_ = false;
};

struct VideoFile {
  fs::path path;
  std::optional<std::uint32_t> restarts;
  std::optional<Sum> said;
};

/// What the two eyes' threads both look at, and neither changes.
struct Recording {
  const Table& live;
  const Table* patches;  // null: there are none
  In<std::uint64_t> pulse;
  In<std::uint32_t> run, restarts, settings;
  /// First row of each count of the pulses, and one past the last.
  std::vector<std::size_t> counts;
  double before_ms, after_ms;
};

class EyeReader {
 public:
  EyeReader(const Recording& recording, std::size_t side, const CameraFacts& camera, EyeSettings settings, std::vector<Change> changes, std::uint32_t number,
            std::vector<VideoFile> video, Chunks& out)
      : r_(recording), camera_(camera), live_(recording.live, kEyes[side]), find_(settings.find),
        finder_(settings.find, static_cast<int>(camera.width), static_cast<int>(camera.height), static_cast<float>(camera.um_per_px)),
        judge_(settings.judge, camera.rate_hz), changes_(std::move(changes)), number_(number),
        stand_in_(static_cast<int>(camera.width), static_cast<int>(camera.height), camera.um_per_px), video_(std::move(video)), out_(out) {
    const auto pulses = [&](double ms) { return static_cast<std::uint64_t>(std::ceil(ms * camera.rate_hz / 1000 - 1e-9)); };
    before_ = pulses(recording.before_ms), after_ = pulses(recording.after_ms);
    if (recording.patches) patches_.emplace(*recording.patches, kEyes[side]);
    chunk_.reserve(kRowsAtOnce);
  }

  void run() {
    for (const VideoFile& file : video_) read(file);
    up_to(r_.live.rows());
    while (!held_.empty()) give_first();
    if (!chunk_.empty()) out_.put(std::move(chunk_));
  }

  RetrackCounts::OneEye counts;
  Json files = Json::array();  // what of the video was read

 private:
  // The video -------------------------------------------------------------------------------------------------------------

  void read(const VideoFile& file) {
    const Descriptor fd = open_to_read(file.path);
    const std::string name = file.path.filename().string();
    std::vector<std::byte> held;
    Crc32 crc;
    Sum sum;
    std::uint64_t images = 0;
    const std::uint64_t without = counts.no_row;
    std::size_t last_record = kImageHeaderBytes + static_cast<std::size_t>(camera_.width * camera_.height);
    const auto take = [&](std::span<const std::byte> bytes) {
      crc.add(bytes);
      sum.bytes += bytes.size();
      held.insert(held.end(), bytes.begin(), bytes.end());
      // Each record by its own header: version 1 or 2, of 8 bits a pixel or more.
      // What is not a header is a cut while it is shorter than the record before it: a killed program's last, unfinished one.
      std::size_t at = 0;
      for (; held.size() - at >= kImageHeaderLeast; ++images) {
        const std::span rest = std::span(held).subspan(at);
        const std::size_t head = image_header_bytes(rest);
        if (head == 0 && rest.size() < last_record) break;
        if (head == 0) no(name + ": damaged, or no video");
        if (rest.size() < head) break;
        const auto header = unpack_image_header(rest);
        if (!header || header->width != camera_.width || header->height != camera_.height) no(name + ": damaged, or images of another size");
        const std::size_t record = head + pixel_bytes(*header);
        if (rest.size() < record) break;
        const std::span pixels(reinterpret_cast<const std::uint8_t*>(rest.data()) + head, record - head);
        if (header->format == PixelFormat::mono8) {
          image(*header, file.restarts, pixels);
        } else {
          eight_.resize(static_cast<std::size_t>(camera_.width * camera_.height));
          to_eight(pixels, header->format, header->bits, eight_);  // as the finder saw it live
          image(*header, file.restarts, eight_);
        }
        at += record, last_record = record;
      }
      held.erase(held.begin(), held.begin() + static_cast<std::ptrdiff_t>(at));
    };
    const bool packed = file.path.extension() == ".ximz";
    try {
      if (packed) {
        unpack(fd.get(), 2, take);
      } else {
        std::vector<std::byte> some(kBytesAtOnce);
        while (const std::size_t got = read_from(fd.get(), some)) take(std::span(some).first(got));
      }
    } catch (const PackError& e) {
      no(name + ": " + e.what());
    }
    sum.crc32 = crc.value();
    compare(name, sum, file.said);
    Json one{{"file", "video/" + name}};
    one.update(json_of(sum));
    one.update({{"sum_compared", file.said.has_value()}, {"images", images}, {"of_no_row", counts.no_row - without}, {"cut_bytes", held.size()}});
    files.push_back(std::move(one));
  }

  void image(const ImageHeader& header, std::optional<std::uint32_t> restarts, std::span<const std::uint8_t> pixels) {
    const auto row = row_of(header, restarts);
    if (!row) {
      ++counts.no_row;
      return;
    }
    up_to(*row);
    settings_for(*row);
    const Found found = finder_.find(pixels, judge_.p1_held(header.pulse));
    ++counts.video;
    judged(found, judge_.judge(found, camera_.um_per_px, header.pulse), Source::video);
  }

  /// The row of an image, from the next one on: that of its pulse, in which an image came at that time of the camera's; where the camera
  /// gave no time, at that time of this PC's.
  std::optional<std::size_t> row_of(const ImageHeader& header, std::optional<std::uint32_t> restarts) const {
    for (std::size_t n = 0; n + 1 < r_.counts.size(); ++n) {
      const std::size_t first = std::max(r_.counts[n], next_), end = r_.counts[n + 1];
      if (first >= end || (restarts && r_.restarts(first) != *restarts)) continue;
      std::size_t low = first, high = end;
      while (low < high) {
        const std::size_t middle = low + (high - low) / 2;
        if (r_.pulse(middle) < header.pulse) low = middle + 1;
        else high = middle;
      }
      if (low < end && r_.pulse(low) == header.pulse && live_.came(low) && live_.camera_ns(low) == header.camera_ns &&
          (knows_time(header.camera_ns) || live_.arrived_ns(low) == header.arrived_ns)) {
        return low;
      }
    }
    return std::nullopt;
  }

  // Rows whose image is in no video ------------------------------------------------------------------------------------------

  void up_to(std::size_t row) {
    while (next_ < row) {
      const std::size_t at = next_;
      settings_for(at);
      if (!live_.came(at)) {
        give(Read{});
        continue;
      }
      std::size_t record = 0;
      if (!patch_of(at, record)) {
        ++counts.nothing;
        Read none;
        none.eye.sent.fine_mark = none.eye.sent.coarse_mark = none.eye.judged_fine = none.eye.judged_coarse = kNotReadAgain;
        give(std::move(none));
        continue;
      }
      ++counts.patches;
      const Found found = stand_in_.read(finder_, judge_.p1_held(r_.pulse(at)), find_, live_(at), (*patches_)(record));
      judged(found, judge_.judge(found, camera_.um_per_px, r_.pulse(at)), Source::patches);
    }
  }

  bool patch_of(std::size_t row, std::size_t& record) {
    if (!patches_) return false;
    while (next_patch_ < r_.patches->rows() && patches_->row(next_patch_) < row) ++next_patch_;
    record = next_patch_;
    if (record == r_.patches->rows() || patches_->row(record) != row) return false;
    return patches_->p1_at(record)[0] >= 0 || patches_->p4_at(record)[0] >= 0;
  }

  // Both -----------------------------------------------------------------------------------------------------------------------

  void settings_for(std::size_t row) {
    const std::uint32_t number = r_.settings(row), run = r_.run(row);
    const std::uint64_t pulse = r_.pulse(row);
    while (changed_ < changes_.size()) {
      const Change& next = changes_[changed_];
      // A row without a sample has the number of the one before it. Its images know the pulse.
      const bool later = std::any_of(changes_.begin() + static_cast<std::ptrdiff_t>(changed_), changes_.end(), [&](const Change& c) { return c.number == number; });
      if (!later && !(run == next.run && pulse >= next.pulse)) break;
      Finder finder(next.to.find, static_cast<int>(camera_.width), static_cast<int>(camera_.height), static_cast<float>(camera_.um_per_px));
      finder.follow(finder_);
      finder_ = std::move(finder);
      find_ = next.to.find;
      judge_.change(next.to.judge);
      number_ = next.number;
      ++changed_;
    }
    if (number != 0 && number_ != 0 && number != number_ && !before_change(number)) {
      no("the rows say settings number " + std::to_string(number) + " and settings.jsonl does not have it. Give a file with --settings");
    }
  }
  /// The number of settings used before: a row without a sample.
  bool before_change(std::uint32_t number) const { return changed_ > 0 && number < number_; }

  void judged(const Found& found, live::EyeSample sample, Source source) {
    Read out;
    EyeRow& eye = out.eye;
    out.source = source;
    eye.found = as_row(found);
    const auto f32 = [](double v) { return static_cast<float>(v); };
    if (source == Source::patches) {
      // The pupil and the lids are as they were found live: good for judging the reflections, and read again by nobody.
      FoundRow only;
      only.p1 = eye.found.p1, only.p1_height = eye.found.p1_height, only.p1_sigma_px = eye.found.p1_sigma_px, only.p1_misfit = eye.found.p1_misfit;
      only.p4 = eye.found.p4, only.p4_height = eye.found.p4_height, only.p4_sigma_px = eye.found.p4_sigma_px, only.p4_misfit = eye.found.p4_misfit;
      eye.found = only;
      sample.pupil_mm = sample.lid_upper_mm = sample.lid_lower_mm = live::kNaN;
      sample.coarse = {live::kNaN, live::kNaN}, sample.coarse_confidence = 0;
      if (sample.coarse_mark != Mark::blink) sample.coarse_mark = kNotReadAgain;
      // Not in the pixels that were kept: it may have been elsewhere.
      if ((sample.fine_mark == Mark::p1_lost && !std::isfinite(found.p1[0])) || (sample.fine_mark == Mark::p4_lost && !std::isfinite(found.p4[0]))) {
        sample.fine_mark = kNotReadAgain;
      }
    } else if (sample.coarse_mark != Mark::good) {
      eye.refused_coarse = {f32(found.pupil[0] - found.p1[0]), f32(found.pupil[1] - found.p1[1])};
    }
    if (sample.fine_mark != Mark::good) eye.refused_fine = {f32(found.p1[0] - found.p4[0]), f32(found.p1[1] - found.p4[1])};
    eye.sent = sample;
    eye.judged_fine = sample.fine_mark, eye.judged_coarse = sample.coarse_mark;
    give(std::move(out));
  }

  /// The result for the next row. It waits until no blink can reach back to it.
  void give(Read one) {
    const std::size_t row = next_++;
    const std::uint64_t pulse = r_.pulse(row);
    const std::uint32_t count = r_.restarts(row);
    if (count != count_) count_ = count, padded_to_ = 0;
    if (one.eye.judged_fine == Mark::blink) {
      for (auto& [at, its_count, waits] : held_) {
        if (its_count == count && at + before_ >= pulse) waits.eye.blink_padded = true;
      }
      padded_to_ = pulse + after_ + 1;
    }
    one.eye.blink_padded = pulse < padded_to_;
    if (live_.came(row)) ++counts.came;
    held_.emplace_back(pulse, count, std::move(one));
    while (std::get<1>(held_.front()) != count || std::get<0>(held_.front()) + before_ < pulse) give_first();
  }

  void give_first() {
    chunk_.push_back(std::move(std::get<2>(held_.front())));
    held_.pop_front();
    if (chunk_.size() < kRowsAtOnce) return;
    out_.put(std::move(chunk_));
    chunk_ = {};
    chunk_.reserve(kRowsAtOnce);
  }

  const Recording& r_;
  const CameraFacts camera_;
  const LiveEye live_;
  std::optional<LivePatches> patches_;
  std::vector<std::uint8_t> eight_;  // a deeper image as 8 bits a pixel
  Settings find_;
  Finder finder_;
  Judge judge_;
  const std::vector<Change> changes_;
  std::size_t changed_ = 0;
  std::uint32_t number_;
  StandIn stand_in_;
  const std::vector<VideoFile> video_;
  Chunks& out_;
  std::size_t next_ = 0, next_patch_ = 0;
  std::uint64_t before_, after_, padded_to_ = 0;
  std::uint32_t count_ = 0;
  std::deque<std::tuple<std::uint64_t, std::uint32_t, Read>> held_;
  Chunk chunk_;
};

// What is written --------------------------------------------------------------------------------------------------------------

/// One eye's columns that reading again does not touch.
const std::set<std::string_view> kAsLive{"frame", "camera_ns", "arrived_ns", "exposure_ns", "torsion_deg", "came", "said_by", "lamp", "barcode", "reserved"};

/// A row as `live.bin` has it, with what was read again in its place, and after it where each eye's numbers come from.
class Rows {
 public:
  Rows(const Table& live, std::optional<std::uint32_t> number) : live_(live), settings_at_(live.offset("settings", 4)), number_(number) {
    for (std::size_t k = 0; k < 2; ++k) {
      eye_columns([&](std::string_view, const Column& column, const auto& value) {
        const bool again = !kAsLive.contains(column.name);
        at_[k].push_back(again ? std::optional(live.offset(kEyes[k] + ("_" + std::string(column.name)), sizeof(value))) : std::nullopt);
      }, "", EyeRow{});
    }
  }

  static constexpr std::size_t kMore = 8;
  std::size_t bytes() const noexcept { return live_.row_bytes() + kMore; }

  void put(std::span<std::byte> out, std::size_t row, const std::array<const Read*, 2>& eyes) const {
    std::ranges::copy(live_.row(row), out.begin());
    if (number_) ByteWriter(out.data() + settings_at_).put(*number_);
    std::fill(out.end() - kMore, out.end(), std::byte{0});
    for (std::size_t k = 0; k < 2; ++k) {
      std::size_t n = 0;
      eye_columns([&](std::string_view, const Column&, const auto& value) {
        if (const auto at = at_[k][n++]) ByteWriter(out.data() + *at).put(value);
      }, "", eyes[k]->eye);
      ByteWriter(out.data() + live_.row_bytes() + k).put(eyes[k]->source);
    }
  }

  Json described() const {
    Json columns = live_.columns();
    for (Json& one : columns) {
      const std::string name = one.at("name");
      const std::size_t eye = name.starts_with("left_") ? 5 : name.starts_with("right_") ? 6 : 0;
      const std::string in_eye = name.substr(eye);
      bool known = false;
      if (eye > 0) eye_columns([&](std::string_view, const Column& column, const auto&) { known |= column.name == in_eye; }, "", EyeRow{});
      std::string means = one.at("means");
      if (eye == 0 || !known || kAsLive.contains(in_eye)) {
        if (name != "settings" || !number_) means = "as in live.bin: " + means;
      } else if (in_eye == "fine_mark" || in_eye == "coarse_mark") {
        means = "the mark of " + in_eye.substr(0, in_eye.find('_')) + ", as read again; see marks";
      } else if (in_eye == "judged_fine_mark" || in_eye == "judged_coarse_mark") {
        means = "the same as " + in_eye.substr(7) + ": nothing comes late here";
      } else if (const std::size_t at = means.find("as sent"); at != std::string::npos) {
        means.replace(at, 7, "as read again");
      }
      one["means"] = means;
    }
    std::size_t at = live_.row_bytes();
    for (const char* eye : kEyes) {
      columns.push_back({{"name", std::string(eye) + "_source"}, {"type", "u8"}, {"offset", at++}, {"unit", nullptr}, {"clock", nullptr},
                         {"means", "what this eye's numbers were read from; see sources"}});
    }
    columns.push_back({{"name", "more_reserved"}, {"type", "u8"}, {"shape", {kMore - 2}}, {"offset", at}, {"unit", nullptr}, {"clock", nullptr}, {"means", "0"}});
    return {{"file", "rows.bin"}, {"bytes", bytes()}, {"columns", columns}};
  }

 private:
  const Table& live_;
  const std::size_t settings_at_;
  const std::optional<std::uint32_t> number_;
  std::array<std::vector<std::optional<std::size_t>>, 2> at_;
};

void sync(const fs::path& folder) {
  const Descriptor fd(::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (!fd || ::fsync(fd.get()) != 0) no(folder.filename().string(), errno);
}

/// `improved/<n>.part`, made by us alone, and `<n>` when all is well. Taken away again if it ends otherwise.
class Folder {
 public:
  explicit Folder(const fs::path& storage) : improved_(storage / "improved") {
    if (::mkdir(improved_.c_str(), 0755) != 0 && errno != EEXIST) no("improved", errno);
    if (!fs::is_directory(fs::symlink_status(improved_))) no("improved: not a folder of its own");
    for (const auto& one : fs::directory_iterator(improved_)) {
      const std::string name = one.path().filename().string();
      const std::size_t digits = std::min(name.find_first_not_of("0123456789"), name.size());
      if (digits > 0 && digits < 9) number_ = std::max<std::uint32_t>(number_, static_cast<std::uint32_t>(std::stoul(name.substr(0, digits))));
    }
    do {
      path_ = improved_ / (std::to_string(++number_) + ".part");
      if (::mkdir(path_.c_str(), 0755) == 0) return;
    } while (errno == EEXIST);
    no(path_.filename().string(), errno);
  }
  ~Folder() {
    std::error_code ignored;
    if (!done_) fs::remove_all(path_, ignored);
  }
  Folder(const Folder&) = delete;
  Folder& operator=(const Folder&) = delete;

  const fs::path& path() const noexcept { return path_; }
  std::uint32_t number() const noexcept { return number_; }
  fs::path finish() {
    const fs::path to = improved_ / std::to_string(number_);
    sync(path_);
    if (std::rename(path_.c_str(), to.c_str()) != 0) no(to.filename().string(), errno);
    done_ = true;
    sync(improved_);
    return to;
  }

 private:
  const fs::path improved_;
  fs::path path_;
  std::uint32_t number_ = 0;
  bool done_ = false;
};

/// Whatever becomes of the writer, the eyes' threads are told and waited for.
class Threads {
 public:
  Threads(std::array<EyeReader, 2>& eyes, std::array<Chunks, 2>& chunks) : chunks_(chunks) {
    for (std::size_t k = 0; k < 2; ++k) {
      threads_[k] = std::thread([this, &eyes, k] {
        try {
          eyes[k].run();
        } catch (const Chunks::Over&) {
        } catch (...) {
          failed_[k] = std::current_exception();
        }
        chunks_[k].end();
      });
    }
  }
  ~Threads() { join(); }
  Threads(const Threads&) = delete;
  Threads& operator=(const Threads&) = delete;
  /// Throws what one of them threw.
  void finish() {
    join();
    for (const auto& one : failed_) {
      if (one) std::rethrow_exception(one);
    }
  }

 private:
  void join() {
    for (std::size_t k = 0; k < 2; ++k) {
      chunks_[k].end();
      if (threads_[k].joinable()) threads_[k].join();
    }
  }
  std::array<Chunks, 2>& chunks_;
  std::array<std::exception_ptr, 2> failed_;
  std::array<std::thread, 2> threads_;
};

// What there is to read -------------------------------------------------------------------------------------------------------

/// Nobody writes this recording or takes it away while it is read. On the lab's storage nobody does either once the copy is whole.
Descriptor held_to_read(const fs::path& storage, const Json& stored) {
  Descriptor folder(::open(storage.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (!folder) no(storage.string(), errno);
  if (stored.contains("copied")) {
    if (!stored.at("copied").value("whole", false)) no("the copying to this storage has not come to its end. Run xgaze-copy again");
    return Descriptor(folder.release());
  }
  const Held held = holder_of(folder.get());
  if (held == Held::recorder) no("this recording is being made, or read again by another xgaze-retrack, right now");
  if (held == Held::copier || !try_lock(folder.get(), LOCK_SH)) no("xgaze-copy is at this recording right now");
  return Descriptor(folder.release());
}

void not_moved(const fs::path& storage) {
  std::size_t gone = 0;
  for (const Json& line : lines_of(storage / "copies.jsonl")) {
    if (line.value("event", "") == "checked" && !fs::exists(storage / line.value("file", ""))) ++gone;
  }
  if (gone > 0) no(std::to_string(gone) + " files of this recording are on the lab's storage now, and not here. Give its folder there");
}

/// That eye's files in order, and the names of those that have a description and are not there.
std::pair<std::vector<VideoFile>, Json> videos_of(const fs::path& storage, const std::string& eye, const std::string& recording) {
  std::map<unsigned long, VideoFile> out;
  Json missing = Json::array();
  std::vector<fs::path> all;
  if (fs::is_directory(storage / "video")) {
    for (const auto& one : fs::directory_iterator(storage / "video")) all.push_back(one.path());
  }
  std::ranges::sort(all);  // an original goes before its own packed copy
  for (const fs::path& path : all) {
    const std::string stem = path.stem().string(), ending = path.extension().string();
    if (!stem.starts_with(eye + "-") || stem.find_first_not_of("0123456789", eye.size() + 1) != std::string::npos || stem.size() == eye.size() + 1) continue;
    const auto beside = [&](const char* with) { return fs::path(path).replace_extension(with); };
    const std::optional<Json> about = fs::exists(beside(".json")) ? std::optional(json_of(beside(".json"))) : std::nullopt;
    if (about && about->value("recording", "") != recording) no("video/" + stem + ".json: of another recording");
    if (ending == ".json") {
      if (about->value("kept", "") != "for now" && !fs::exists(beside(".ximg")) && !fs::exists(beside(".ximz"))) missing.push_back("video/" + stem);
    } else if (ending == ".ximg" || ending == ".ximz") {
      if (ending == ".ximz" && !about) no("video/" + stem + ".ximz: a copy without its description: the copying was stopped. Run xgaze-copy again");
      VideoFile file{path, std::nullopt, std::nullopt};
      if (about && about->contains("restarts")) file.restarts = about->at("restarts").get<std::uint32_t>();
      if (about) file.said = sum_in(*about);
      out.emplace(std::stoul(stem.substr(eye.size() + 1)), std::move(file));
    }
  }
  std::vector<VideoFile> files;
  for (auto& [number, file] : out) files.push_back(std::move(file));
  return {std::move(files), missing};
}

CameraFacts camera_in(const Json& said) {
  CameraFacts out{};
  out.name = said.at("name").get<std::string>();
  out.width = said.at("width_px").get<std::int64_t>(), out.height = said.at("height_px").get<std::int64_t>();
  out.um_per_px = said.at("um_per_px").get<double>(), out.rate_hz = said.at("rate_hz").get<double>();
  if (out.width < 1 || out.height < 1 || out.width > 0xFFFF || out.height > 0xFFFF) no("live.json: a camera of no size");
  return out;
}

RetrackCounts read_all(const RetrackOptions& options) {
  const fs::path session(options.session), storage(options.storage);
  const auto say = [&](const std::string& line) {
    if (options.say) options.say(line);
  };
  const Json about = json_of(session / "live.json"), stored = json_of(storage / "storage.json");
  if (about.value("format", "") != "xeyes-files" || about.value("version", Json()) != 1) no("live.json: not xeyes-files version 1");
  if (stored.value("format", "") != "xeyes-storage" || stored.value("version", Json()) != 1) no("storage.json: not xeyes-storage version 1");
  const std::string id = about.at("recording");
  if (stored.at("recording") != id) no("these two folders are of two different recordings");
  const Descriptor held = held_to_read(storage, stored);
  not_moved(storage);

  // The measurements and the patches, every byte compared.
  const Json &closed = about.at("closed"), &stored_closed = stored.at("closed");
  const Table live(session / "live.bin", about.at("rows"), closed.is_null() ? std::nullopt : sum_in(closed.at("live.bin")));
  if (live.rows() == 0) no("live.bin: no rows");
  std::optional<Sum> patches_said = stored_closed.is_null() ? std::nullopt : sum_in(stored_closed.at("patches.bin"));
  if (!patches_said && stored.contains("copied") && !stored.at("copied").at("patches.bin").is_null()) patches_said = sum_in(stored.at("copied").at("patches.bin"));
  std::optional<Table> patches;
  if (fs::exists(storage / "patches.bin")) patches.emplace(storage / "patches.bin", stored.at("patches"), patches_said);
  else say("patches.bin is not there: what is in no video stays unread");
  if (closed.is_null()) say("this recording was never closed: it is read as far as it goes");

  const Json& pad = about.at("blink_pad");
  Recording recording{live, patches ? &*patches : nullptr, {live, "pulse"}, {live, "run"}, {live, "restarts"}, {live, "settings"}, {0}, pad.at("before_ms"), pad.at("after_ms")};
  for (std::size_t row = 1; row < live.rows(); ++row) {
    if (recording.restarts(row) != recording.restarts(row - 1)) recording.counts.push_back(row);
  }
  recording.counts.push_back(live.rows());

  // The settings.
  std::array<CameraFacts, 2> cameras;
  std::array<EyeSettings, 2> settings;
  std::array<std::vector<Change>, 2> changes;
  std::uint32_t number = about.at("settings_number");
  Json set_by{{"from", "the recording"}};
  for (std::size_t k = 0; k < 2; ++k) cameras[k] = camera_in(about.at("eyes").at(kEyes[k]).at("camera"));
  if (options.settings.empty()) {
    for (std::size_t k = 0; k < 2; ++k) {
      for (const auto& [name, to] : about.at("eyes").at(kEyes[k]).at("settings").items()) set(name, to, settings[k].find, settings[k].judge);
    }
    std::array<EyeSettings, 2> now = settings;
    Json taken = Json::array();
    const std::vector<Json> lines = lines_of(session / "settings.jsonl");
    for (std::size_t n = 0; n < lines.size(); ++n) {
      const Json& line = lines[n];
      const std::size_t k = line.at("eye") == "right" ? 1 : 0;
      set(line.at("setting"), line.at("is"), now[k].find, now[k].judge);
      taken.push_back({{"number", line.at("number")}, {"pulse", line.at("pulse")}, {"run", line.at("run")}, {"eye", line.at("eye")}, {"setting", line.at("setting")}, {"is", line.at("is")}});
      if (n + 1 < lines.size() && lines[n + 1].at("number") == line.at("number")) continue;  // one change of several settings
      for (std::size_t eye = 0; eye < 2; ++eye) changes[eye].push_back({line.at("number"), line.at("run"), line.at("pulse"), now[eye]});
    }
    set_by["changes"] = taken;
  } else {
    const Setup setup = load_setup(options.settings);
    for (std::size_t k = 0; k < 2; ++k) {
      const CameraFacts &is = setup.eyes[k].camera, &was = cameras[k];
      if (is.width != was.width || is.height != was.height || is.um_per_px != was.um_per_px || is.rate_hz != was.rate_hz) {
        no(std::string("the settings are for another ") + kEyes[k] + " camera than this recording's: its size, rate or um per pixel differs");
      }
      settings[k] = {setup.eyes[k].find, setup.eyes[k].judge};
    }
    number = setup.number;
    set_by = {{"from", "a file"}, {"file", fs::path(options.settings).filename().string()}};
  }
  set_by["number"] = number;
  for (std::size_t k = 0; k < 2; ++k) set_by[kEyes[k]] = said(settings[k].find, settings[k].judge);

  // The eyes' readers, and the memory they need, before anything is made.
  std::array<Chunks, 2> chunks;
  std::array<Json, 2> missing;
  const auto reader = [&](std::size_t k) {
    auto [files, gone] = videos_of(storage, kEyes[k], id);
    for (const Json& one : gone) say(one.get<std::string>() + ": not there, though its description is. Its images are read from patches");
    missing[k] = gone;
    return EyeReader(recording, k, cameras[k], settings[k], std::move(changes[k]), options.settings.empty() ? number : 0, std::move(files), chunks[k]);
  };
  std::array<EyeReader, 2> eyes{reader(0), reader(1)};

  Folder folder(storage);
  const Rows rows(live, options.settings.empty() ? std::nullopt : std::optional(number));
  Sum sum;
  {
    const fs::path path = folder.path() / "rows.bin";
    const Descriptor file(::open(path.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0644));
    if (!file) no("rows.bin", errno);
    Crc32 crc;
    Threads threads(eyes, chunks);
    std::vector<std::byte> bytes;
    std::size_t row = 0;
    for (;;) {
      const auto left = chunks[0].take(), right = chunks[1].take();
      if (!left || !right) break;
      bytes.resize(left->size() * rows.bytes());
      for (std::size_t n = 0; n < left->size(); ++n, ++row) {
        rows.put(std::span(bytes).subspan(n * rows.bytes(), rows.bytes()), row, {&(*left)[n], &right->at(n)});
      }
      if (const auto [wrote, error] = write_to(file.get(), bytes); error) no("rows.bin", error);
      crc.add(bytes);
      sum.bytes += bytes.size();
    }
    threads.finish();
    if (row != live.rows()) no("rows.bin: " + std::to_string(row) + " rows, and live.bin has " + std::to_string(live.rows()));
    if (::fsync(file.get()) != 0) no("rows.bin", errno);
    sum.crc32 = crc.value();
  }

  RetrackCounts out;
  out.number = folder.number(), out.rows = live.rows();
  Json marks = about.at("marks"), counted = Json::object(), video = Json::array(), not_there = Json::array();
  marks.push_back("not read again");
  for (std::size_t k = 0; k < 2; ++k) {
    const RetrackCounts::OneEye& c = out.eyes[k] = eyes[k].counts;
    counted[kEyes[k]] = {{"came", c.came}, {"video", c.video}, {"patches", c.patches}, {"nothing", c.nothing}, {"video_of_no_row", c.no_row}};
    for (const Json& one : eyes[k].files) video.push_back(one);
    for (const Json& one : missing[k]) not_there.push_back(one);
  }
  const auto table = [](const Table& t, const Json& its_closed) {
    Json one = json_of(t.sum());
    one.update({{"sum_compared", !its_closed.is_null()}, {"cut_bytes", t.cut()}});
    return one;
  };
  if (!patches) not_there.push_back("patches.bin");
  const Json description{
      {"format", "xeyes-improved"},
      {"version", 0},
      {"recording", id},
      {"session", about.value("session", Json(nullptr))},
      {"animal", about.value("animal", Json(nullptr))},
      {"number", folder.number()},
      {"program", {{"name", "wl-xeyes"}, {"version", version()}}},
      {"made_lab_ns", std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count()},
      {"byte_order", "little"},
      {"rate_hz", about.at("rate_hz")},
      {"rows", rows.described()},
      {"marks", marks},
      {"sources", {"nothing: no image came, or none was kept", "video", "patches: P1 and P4 only, judged with the pupil and the lids as they were found live"}},
      {"settings", set_by},
      {"blink_pad", pad},
      {"input",
       {{"made_by", about.at("program")},
        {"closed", !closed.is_null()},
        {"live.bin", table(live, closed)},
        {"patches.bin", patches ? table(*patches, patches_said ? Json(true) : Json(nullptr)) : Json(nullptr)},
        {"video", video},
        {"not_there", not_there}}},
      {"images", counted},
      {"closed", {{"rows", live.rows()}, {"rows.bin", json_of(sum)}}},
  };
  if (const int error = write_json(folder.path() / "improved.json", description)) no("improved.json", error);
  out.folder = folder.finish().string();
  return out;
}

}  // namespace

RetrackCounts read_again(const RetrackOptions& options) {
  try {
    return read_all(options);
  } catch (const Json::exception& e) {
    throw RecordError(std::string("live.json, storage.json or settings.jsonl is not as this program knows it: ") + e.what());
  } catch (const fs::filesystem_error& e) {
    throw RecordError(e.what());
  } catch (const PackError& e) {
    throw RecordError(e.what());
  } catch (const std::invalid_argument& e) {
    throw RecordError(std::string("settings the finder cannot use: ") + e.what());
  }
}

}  // namespace xgaze
