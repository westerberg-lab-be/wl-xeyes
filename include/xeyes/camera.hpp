#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "xeyes/live.hpp"

/// One interface for every camera, and the three that need no hardware: simulated, played from a file,
/// and pushed image by image. `docs/contracts/raw-video.md` is the record an image travels in.
namespace xeyes {

// One image's record -------------------------------------------------------------------------------

inline constexpr std::uint16_t kImageVersion = 1;
inline constexpr std::size_t kImageHeaderBytes = 48;

/// A camera does not know whose eye it sees. Whoever opened it does, and says so before a record is
/// written: `pack` refuses `not_stated`.
enum class Eye : std::uint8_t { left = 0, right = 1, not_stated = 255 };

struct ImageHeader {
  Eye eye = Eye::not_stated;
  live::Barcode barcode = live::Barcode::unknown;
  std::uint64_t frame = 0;
  std::uint64_t pulse = 0;
  std::int64_t camera_ns = 0;     ///< start of the exposure, on the camera's own clock
  std::uint32_t exposure_ns = 0;
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  std::int64_t arrived_ns = 0;    ///< this PC's monotonic time; 0 not known

  bool operator==(const ImageHeader&) const = default;
};

/// 48, the bytes written. 0, with nothing written, if `out` is too small or the format forbids it.
std::size_t pack(const ImageHeader& header, std::span<std::byte> out) noexcept;

/// Nothing if the first 48 bytes of `data` are not a header the format allows.
std::optional<ImageHeader> unpack_image_header(std::span<const std::byte> data) noexcept;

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

  bool operator==(const CameraFacts&) const = default;
};

/// **What a camera says of itself**, read back from it once it is open: for the files (`camera_read` in the recording's description,
/// `docs/contracts/xeyes-files.md`). **Never copied from its toml file**, which says what it should be. Each is nothing where the
/// camera does not say. A simulated camera answers from its own model.
struct CameraReport {
  /// How it was read: "from the camera", "from the simulation's model", or why nothing is known.
  std::string read;
  std::optional<std::string> maker, model, serial, firmware;
  std::optional<std::string> gain_mode;  ///< gain and conversion gain as set, in the maker's words
  std::optional<double> gain_db, black_level;
  std::optional<std::string> pixel_format;
  std::optional<std::int64_t> bits;
  /// Where the image lies on the sensor: column and row of its first pixel, its width and height.
  std::optional<std::array<std::int64_t, 4>> roi;
  std::optional<std::array<std::int64_t, 2>> binning;
  std::optional<bool> flip_x, flip_y;
  std::optional<std::string> trigger_source, trigger_edge;
  std::optional<std::int64_t> trigger_delay_ns;
  std::optional<std::string> exposure_mode;
  /// Pixel repair, and every other correction the camera makes by itself: on or off, and the pixels it repairs.
  std::optional<bool> pixel_repair;
  std::optional<std::vector<std::array<std::int64_t, 2>>> repaired_pixels;
  std::optional<std::string> corrections;
  /// Its lines: which input bit is the barcode, what its exposure output does, and whether it is the one that feeds the sync box.
  std::optional<std::int64_t> barcode_bit;
  std::optional<std::string> exposure_out;
  std::optional<bool> feeds_sync_box;
  /// What moment its time stamp marks, as the camera has it, and how far off that may be. **`ImageHeader::camera_ns` is always the
  /// start of the exposure:** a back end whose camera stamps another moment moves it there, and says so here.
  std::optional<std::string> time_stamp_marks;
  std::optional<std::int64_t> time_stamp_error_ns;
  /// Every other feature it has, by its own name and as text: the whole tree, where a camera gives one.
  std::vector<std::pair<std::string, std::string>> features;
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
  std::span<const std::uint8_t> pixels;  ///< width x height, row by row from the top
  ImageHeader header;
};
/// No image in the time given. Ask again.
struct Waited {};
/// The camera is gone, and nobody asked it to go.
struct Lost {
  std::string_view why;
};
/// No more images: the end of the file, the sender closed, `stop`; or what came is no image.
struct Ended {
  std::string_view why;
};
using Next = std::variant<Image, Waited, Lost, Ended>;

/// open, set, arm, next..., stop; and open again to start over. One thread at a time. It knows nothing
/// about eyes. Images come in the camera's order; a number left out is an image nobody will get.
class Camera {
 public:
  virtual ~Camera() = default;
  Camera(const Camera&) = delete;
  Camera& operator=(const Camera&) = delete;

  /// What the camera is, and the rate and exposure it is set to.
  const CameraFacts& facts() const noexcept { return facts_; }

  /// Everything that can fail or takes memory. Throws `CameraError`.
  void open();

  /// Whether the camera took it, under a name of `facts`. One that cannot change it says false.
  bool set(std::string_view name, double value) noexcept;

  /// Images start now. Throws `CameraError` unless open. From here on nothing allocates or throws.
  void arm();

  /// The next image, waiting for it no longer than `wait`. After `Lost` or `Ended`, the same again.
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
  std::size_t image_bytes() const noexcept { return static_cast<std::size_t>(facts_.width * facts_.height); }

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
  /// 0: the last of every `drop_every` frames and of every `late_every`. Otherwise one in each such
  /// group, at a place the seed picks.
  std::uint64_t rng_seed = 0;

  bool drops(std::uint64_t frame) const noexcept;
  bool delays(std::uint64_t frame) const noexcept;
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

/// Plays a raw video. `paced`, each image waits its turn by the camera times on the file, and
/// `arrived_ns` is when it was ready here. Otherwise all come at once, with their records unchanged.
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
  ImageHeader header_;
  bool unanswered_ = false;
};

}  // namespace xeyes
