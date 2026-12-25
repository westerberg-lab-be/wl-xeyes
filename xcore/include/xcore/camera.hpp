#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "xcore/barcode.hpp"

/// One interface for every camera, and the three that need no hardware: simulated, played from a file,
/// and pushed image by image. `docs/contracts/raw-video.md` is the record an image travels in.
namespace xcore {

// One image's record -------------------------------------------------------------------------------

/// What `pack` writes. Version 1, 48 bytes and one byte a pixel, is still read.
inline constexpr std::uint16_t kImageVersion = 2;
inline constexpr std::size_t kImageHeaderBytes = 72;
inline constexpr std::size_t kImageHeaderBytesV1 = 48;
/// The fewest bytes that say which version a record is, and so how long its header is.
inline constexpr std::size_t kImageHeaderLeast = kImageHeaderBytesV1;

/// A camera does not know whose eye it sees. Whoever opened it does, and says so before a record is
/// written: `pack` refuses `not_stated`.
enum class Eye : std::uint8_t { left = 0, right = 1, not_stated = 255 };

/// How a pixel lies in the record (`docs/contracts/raw-video.md`). The packed ones are one string of bits, least significant first.
enum class PixelFormat : std::uint8_t { mono8 = 0, mono10p = 1, mono12p = 2, mono16 = 3 };
/// "mono8", "mono10p", "mono12p", "mono16"; nothing for a name that is none of them.
std::optional<PixelFormat> pixel_format_named(std::string_view name) noexcept;
std::string_view name_of(PixelFormat format) noexcept;
/// Whether a pixel of so many bits can lie so: mono8 8; mono10p 10; mono12p 12; mono16 10, 12 or 16, in the low bits of a 16-bit word.
bool fits(PixelFormat format, std::uint8_t bits) noexcept;
/// The bytes of a picture of that size and format.
std::size_t pixel_bytes(std::uint16_t width, std::uint16_t height, PixelFormat format) noexcept;

inline constexpr std::uint64_t kTriggersUnknown = 0xFFFFFFFFFFFFFFFF;
inline constexpr std::int32_t kGainUnknown = -2147483647 - 1;
/// A camera's time from here on, either way, is no time: 2^61 ns, 73 years. So the difference of two times always fits.
inline constexpr std::int64_t kNoCameraTimeFrom = std::int64_t{1} << 61;
/// What a back end writes as `ImageHeader::camera_ns` where its camera gives no time. 0 is a time.
inline constexpr std::int64_t kCameraTimeUnknown = std::numeric_limits<std::int64_t>::min();
/// Whether that is a time of the camera's. Ask before counting with it: the difference to one that is none can overflow.
constexpr bool knows_time(std::int64_t camera_ns) noexcept { return camera_ns > -kNoCameraTimeFrom && camera_ns < kNoCameraTimeFrom; }

struct ImageHeader {
  Eye eye = Eye::not_stated;
  Barcode barcode = Barcode::unknown;
  std::uint64_t frame = 0;
  std::uint64_t pulse = 0;
  std::int64_t camera_ns = 0;     ///< start of the exposure, on the camera's own clock; `kCameraTimeUnknown` where it gives none
  std::uint32_t exposure_ns = 0;
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  std::int64_t arrived_ns = 0;    ///< this PC's monotonic time; 0 not known
  // From version 2 on. A version 1 record reads as 8 bits, mono8, and nothing known of the rest.
  std::uint8_t bits = 8;          ///< of each pixel's value
  PixelFormat format = PixelFormat::mono8;
  std::uint16_t lines = 0;        ///< the camera's input lines as it read them for this image: line k in bit k
  std::uint16_t lines_read = 0;   ///< which of `lines` it read: bit k set, line k's state is known
  std::uint64_t triggers = kTriggersUnknown;  ///< the camera's own count of the triggers it was given
  std::int32_t gain_mdb = kGainUnknown;       ///< the gain applied to this image, in thousandths of a dB

  bool operator==(const ImageHeader&) const = default;
};

/// The bytes of this header's picture.
inline std::size_t pixel_bytes(const ImageHeader& h) noexcept { return pixel_bytes(h.width, h.height, h.format); }

/// 72, the bytes written: always version 2. 0, with nothing written, if `out` is too small or the format forbids it.
std::size_t pack(const ImageHeader& header, std::span<std::byte> out) noexcept;

/// How long the header that `data` begins is, by its version: 48 or 72; 0 if its first 48 bytes are no record's.
std::size_t image_header_bytes(std::span<const std::byte> data) noexcept;

/// Nothing if `data` does not begin with a whole header the format allows, of version 1 or 2.
std::optional<ImageHeader> unpack_image_header(std::span<const std::byte> data) noexcept;

/// Pixel `k` of a picture, row by row from the top left, as its value: what any format holds, unpacked.
std::uint16_t pixel_value(std::span<const std::uint8_t> pixels, PixelFormat format, std::size_t k) noexcept;
/// The picture as 8 bits a pixel, each its value's highest 8 bits: what the finder sees of a deeper one. `out` has width x height.
/// Of mono8 a copy. Allocates nothing.
void to_eight(std::span<const std::uint8_t> pixels, PixelFormat format, std::uint8_t bits, std::span<std::uint8_t> out) noexcept;
/// Values as the format lays them out, for the simulation and tests: `out` has `pixel_bytes` of their count.
void lay_out(std::span<const std::uint16_t> values, PixelFormat format, std::span<std::uint8_t> out) noexcept;

// A camera's numbers -------------------------------------------------------------------------------

/// From the end of an exposure to its image in this PC's memory: what the **quickest** image of any half second takes,
/// at least and at most. Measured on the bench; the time promised for every sample rests on it.
struct ImageDelay {
  std::int64_t least_ns;
  std::int64_t most_ns;

  bool operator==(const ImageDelay&) const = default;
};

/// From `cameras/<model>.toml`, under the same names (`width_px`, `height_px`, `image_delay_ms` there). None has a
/// default. `image_delay` alone may be left out, until it is measured: a sample's time is then when its image came.
struct CameraFacts {
  std::string name;
  std::int64_t width;   ///< px
  std::int64_t height;  ///< px
  double pixel_um;
  double um_per_px;  ///< at the eye, with the lens
  double rate_hz;
  double exposure_ms;
  std::int64_t bits;
  double read_noise_e;
  double well_e;
  double dn_per_e;
  double qe_850;
  double camera_below_deg;
  double lamp_below_deg;
  std::optional<ImageDelay> image_delay = std::nullopt;
  /// How the camera is set to send its pixels, and so how they are kept: `pixel_format` in its file. **Left out, mono8**, and then
  /// `bits` is 8 (the PI, 2026-12-13: 10 bits are kept where a camera's file says so).
  PixelFormat pixel_format = PixelFormat::mono8;

  bool operator==(const CameraFacts&) const = default;
};

/// **What a camera says of itself**, read back from it once it is open: for the files (`camera_read` in the recording's description,
/// `docs/contracts/xeyes-files.md`). **Never copied from its toml file**, which says what it should be. Each is nothing where the
/// camera does not say. A simulated camera answers from its own model.
struct CameraReport {
  /// How it was read: "from the camera", "from the simulation's model", or why nothing is known.
  std::string read{};
  std::optional<std::string> maker{}, model{}, serial{}, firmware{};
  std::optional<std::string> gain_mode{};  ///< gain and conversion gain as set, in the maker's words
  std::optional<double> gain_db{}, black_level{};
  std::optional<std::string> pixel_format{};
  std::optional<std::int64_t> bits{};
  /// Where the image lies on the sensor: column and row of its first pixel, its width and height.
  std::optional<std::array<std::int64_t, 4>> roi{};
  std::optional<std::array<std::int64_t, 2>> binning{};
  std::optional<bool> flip_x{}, flip_y{};
  std::optional<std::string> trigger_source{}, trigger_edge{};
  std::optional<std::int64_t> trigger_delay_ns{};
  std::optional<std::string> exposure_mode{};
  /// Pixel repair, and every other correction the camera makes by itself: on or off, and the pixels it repairs.
  std::optional<bool> pixel_repair{};
  std::optional<std::vector<std::array<std::int64_t, 2>>> repaired_pixels{};
  std::optional<std::string> corrections{};
  /// Its lines: which input bit is the barcode, what its exposure output does, and whether it is the one that feeds the sync box.
  std::optional<std::int64_t> barcode_bit{};
  std::optional<std::string> exposure_out{};
  std::optional<bool> feeds_sync_box{};
  /// What moment its time stamp marks, as the camera has it, and how far off that may be. **`ImageHeader::camera_ns` is always the
  /// start of the exposure:** a back end whose camera stamps another moment moves it there, and says so here.
  std::optional<std::string> time_stamp_marks{};
  std::optional<std::int64_t> time_stamp_error_ns{};
  /// Every other feature it has, by its own name and as text: the whole tree, where a camera gives one.
  std::vector<std::pair<std::string, std::string>> features{};
};

/// How warm a camera is now, as it says. Nothing where it does not say.
struct CameraHeat {
  std::optional<double> sensor_c, board_c;
  std::optional<double> powered_s;  ///< since it was switched on
};

/// What the simulation's model says of a camera of these numbers, and how warm it is after so long: what `SimCamera` answers, and
/// what a recording of simulated pictures is told (the golden sessions').
CameraReport simulated_report(const CameraFacts& facts);
CameraHeat simulated_heat(double powered_s) noexcept;

/// What stops a camera from being set up. Once armed, a camera throws nothing.
struct CameraError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

/// Throws `CameraError`, naming the file and the value, if one is missing, unknown, mistyped or not above 0.
CameraFacts load_camera(const std::string& path);

// Time ---------------------------------------------------------------------------------------------

/// What a camera waits on, in ns: this PC's monotonic clock, or one a test moves.
class Clock {
 public:
  virtual ~Clock() = default;
  virtual std::int64_t now() const noexcept = 0;
  virtual void wait_until(std::int64_t ns) noexcept = 0;
};

/// `std::chrono::steady_clock`: on Linux CLOCK_MONOTONIC, as Python's `time.monotonic_ns` is.
Clock& real_clock() noexcept;

/// Stands still until someone waits on it, and is then at once where they waited to. Never goes back.
class SteppedClock final : public Clock {
 public:
  explicit SteppedClock(std::int64_t start_ns = 0) : now_(start_ns) {}
  std::int64_t now() const noexcept override { return now_.load(); }
  void wait_until(std::int64_t ns) noexcept override;

 private:
  std::atomic<std::int64_t> now_;
};

// The interface ------------------------------------------------------------------------------------

/// `pixels` are the camera's own memory: good until the next call of `next` or `stop`.
struct Image {
  std::span<const std::uint8_t> pixels;  ///< width x height, row by row from the top, laid out as `header.format` says
  ImageHeader header;
};
/// No image in the time given. Ask again.
struct Waited {};
/// An image came, and not whole. **There are no pixels, so nothing can be found on it.** It takes the place of its image, in the
/// camera's order, and the camera goes on: ask again. In `header` the back end gives as unknown what it is not sure of: `camera_ns`
/// as `kCameraTimeUnknown`, `arrived_ns` as 0, and so on. **`frame` and `pulse` have no unknown, so nobody may rely on them here.**
struct Broken {
  ImageHeader header;
  std::string_view why;  ///< good for as long as the camera is: a text of the program's, never one made for this image
};
/// The camera is gone, and nobody asked it to go.
struct Lost {
  std::string_view why;
};
/// No more images: the end of the file, the sender closed, `stop`; or what came is no image.
struct Ended {
  std::string_view why;
};
using Next = std::variant<Image, Waited, Broken, Lost, Ended>;

/// What to do with each thing that `next` can say, for `std::visit`: one function for each, and **none for "anything else"**, so that
/// an answer added to `Next` does not compile until everyone who asks a camera has said what it means there.
template <class... Each>
struct Answers : Each... {
  using Each::operator()...;
};
template <class... Each>
Answers(Each...) -> Answers<Each...>;

/// open, set, arm, next..., stop; and open again to start over. One thread at a time. It knows nothing
/// about eyes. Images come in the camera's order; a number left out is an image nobody will get.
class Camera {
 public:
  virtual ~Camera() = default;
  Camera(const Camera&) = delete;
  Camera& operator=(const Camera&) = delete;

  /// What the camera is, and the rate and exposure it is set to.
  const CameraFacts& facts() const noexcept { return facts_; }

  /// Everything that can fail or takes memory. Throws `CameraError`, **and nothing else, whatever `do_open` throws**; the camera is then closed.
  void open();

  /// Whether the camera took it, under a name of `facts`. One that cannot change it says false.
  bool set(std::string_view name, double value) noexcept;

  /// Images start now. Throws `CameraError` unless open, and where it fails; nothing else, whatever `do_arm` throws. From here on nothing
  /// allocates or throws.
  void arm();

  /// The next image, waiting for it no longer than `wait`. After `Lost` or `Ended`, the same again; after `Broken`, the next one.
  Next next(std::chrono::nanoseconds wait) noexcept;

  /// Always allowed. `next` says `Ended` after it.
  void stop() noexcept;

  /// What the camera says of itself, from the thread that owns it. Ask once it is open; one that can say nothing before says so.
  virtual CameraReport report() const { return {.read = "this kind of camera says nothing of itself"}; }
  /// How warm it is now. **From any thread**, at most once a second, while it runs: a back end makes that safe. Nothing: it
  /// does not say.
  virtual std::optional<CameraHeat> heat() const noexcept { return std::nullopt; }

 protected:
  /// Throws `CameraError` for an image size or a number of bits that a record cannot carry.
  explicit Camera(CameraFacts facts);
  bool armed() const noexcept { return state_ == State::armed; }
  std::size_t image_bytes() const noexcept {
    return pixel_bytes(static_cast<std::uint16_t>(facts_.width), static_cast<std::uint16_t>(facts_.height), facts_.pixel_format);
  }

  /// Why this camera does not take an image with that record; empty if it does.
  std::string_view refuses(const std::optional<ImageHeader>& header) const noexcept;
  /// When a wait begun `now` is over. The longest wait has no end, rather than one in the past.
  static std::int64_t until(std::int64_t now, std::chrono::nanoseconds wait) noexcept;

  CameraFacts facts_;

 private:
  enum class State { closed, open, armed };

  virtual void do_open() = 0;
  virtual bool do_set(std::string_view, double) noexcept { return false; }
  virtual void do_arm() = 0;
  virtual Next do_next(std::chrono::nanoseconds wait) noexcept = 0;
  virtual void do_stop() noexcept = 0;

  State state_ = State::closed;
  Next over_ = Ended{"not armed"};  // what `next` says while there is nothing to ask for
};

// The three back ends ------------------------------------------------------------------------------

/// What goes wrong, and when. Left out, nothing does.
struct Faults {
  std::uint64_t drop_every = 0;  ///< one image in so many never comes; 2 or more, 0 none
  std::uint64_t late_every = 0;  ///< one image in so many comes late, and those behind it wait; 0 none
  double late_ms = 0;
  std::optional<std::uint64_t> die_at = std::nullopt;     ///< the frame whose place `Lost` takes
  std::optional<std::uint64_t> freeze_at = std::nullopt;  ///< the first of the frames that never come, with no word
  std::optional<std::uint64_t> clock_step_at = std::nullopt;  ///< from this frame on, the camera's clock is `clock_step_ns` off
  std::int64_t clock_step_ns = 0;
  /// One image in so many comes incomplete: `Broken`, at the moment and with the header its image would have had. 1 is every one, 0 none.
  /// Where several fall on one frame, the freeze goes first, then death, then the drop, then this: a frame that never comes is not broken. A late one
  /// can be broken, and is as late.
  std::uint64_t broken_every = 0;
  /// The camera misses the first so many triggers, as one armed late does: its first frame is a later trigger's, and its count
  /// and its clock start there.
  std::uint64_t missed_first = 0;
  /// 0: the last of every `drop_every` frames, of every `late_every` and of every `broken_every`. Otherwise one in each such
  /// group, at a place the seed picks, for each of the three by itself.
  std::uint64_t rng_seed = 0;

  bool drops(std::uint64_t frame) const noexcept;
  bool delays(std::uint64_t frame) const noexcept;
  bool breaks(std::uint64_t frame) const noexcept;
};

/// Goes round and round `images`, drawn beforehand. Frame k is ready k / `rate_hz` after `arm`, the moment its exposure ends (its
/// `image_delay` is 0): the first exposure began one exposure before `arm`. It waits for whoever is slow. Its pulse is its frame number and its camera's clock starts at 0 with
/// that first exposure. `rate_hz` and `exposure_ms` may be set until then.
class SimCamera final : public Camera {
 public:
  SimCamera(CameraFacts facts, std::vector<std::vector<std::uint8_t>> images, double rate_hz,
            Faults faults = {}, Clock& clock = real_clock());

  /// From its model: the whole sensor, nothing flipped, nothing repaired, its time stamp at the exposure's start.
  CameraReport report() const override;
  /// Its sensor warms from 30 °C toward 40 °C, by a tenth of the way each minute, from when it was made (ASSUMED, a model). It has
  /// no board to tell of.
  std::optional<CameraHeat> heat() const noexcept override;

 private:
  void do_open() override {}
  bool do_set(std::string_view name, double value) noexcept override;
  void do_arm() override;
  Next do_next(std::chrono::nanoseconds wait) noexcept override;
  void do_stop() noexcept override {}

  const std::vector<std::vector<std::uint8_t>> images_;
  const Faults faults_;
  Clock& clock_;
  const std::int64_t made_ns_;
  std::int64_t start_ = 0;
  std::int64_t last_ready_ = 0;
  std::uint64_t frame_ = 0;  // the next one
};

/// An open file or socket, closed with its owner.
class Descriptor {
 public:
  explicit Descriptor(int fd = -1) noexcept : fd_(fd) {}
  ~Descriptor() { reset(); }
  Descriptor(const Descriptor&) = delete;
  Descriptor& operator=(const Descriptor&) = delete;
  void reset(int fd = -1) noexcept;
  int release() noexcept { return std::exchange(fd_, -1); }
  int get() const noexcept { return fd_; }
  explicit operator bool() const noexcept { return fd_ >= 0; }

 private:
  int fd_;
};

/// Plays a raw video. `paced`, each image waits its turn by the arrival times on the file (by its camera times where the file has
/// none; at once where it has neither), and `arrived_ns` is when it was ready here. Otherwise all come at once, with their records unchanged.
class FileCamera final : public Camera {
 public:
  FileCamera(std::string path, bool paced, CameraFacts facts, Clock& clock = real_clock());

  CameraReport report() const override { return {.read = "a video file: it does not say which camera made it, or how that was set"}; }

 private:
  void do_open() override;
  void do_arm() override;
  Next do_next(std::chrono::nanoseconds wait) noexcept override;
  void do_stop() noexcept override { file_.reset(); }

  const std::string path_;
  const bool paced_;
  Clock& clock_;
  Descriptor file_;
  std::vector<std::uint8_t> pixels_;
  std::optional<ImageHeader> waiting_;  // read, and its turn not come
  std::optional<std::int64_t> last_camera_ns_;
  std::int64_t last_arrived_ns_ = 0;
  std::int64_t due_ = 0;
};

/// Takes records from one sender, on a Unix socket it makes at `path`. It answers each with its frame
/// number, 8 bytes, once the image has been used: at the next call of `next`, or at `stop`. For running
/// in step, not for speed: it waits in whole milliseconds, rounded up. An `arrived_ns` of 0 is filled in.
class PushCamera final : public Camera {
 public:
  PushCamera(std::string path, CameraFacts facts);
  ~PushCamera() override { do_stop(); }

  CameraReport report() const override { return {.read = "images pushed by another program: it does not say which camera made them"}; }

 private:
  void do_open() override;
  void do_arm() override {}
  Next do_next(std::chrono::nanoseconds wait) noexcept override;
  void do_stop() noexcept override;
  bool answer() noexcept;

  const std::string path_;
  Descriptor listener_;
  Descriptor sender_;
  std::vector<std::uint8_t> record_;  // header and pixels, as they come
  std::size_t got_ = 0;
  std::size_t head_ = kImageHeaderBytes;  // of the record now coming: by its version
  ImageHeader header_;
  bool unanswered_ = false;
};

}  // namespace xcore
