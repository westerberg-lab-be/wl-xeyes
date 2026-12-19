#pragma once

#include <nlohmann/json.hpp>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "xeyes/camera.hpp"
#include "xeyes/record.hpp"

/// What the recorder's threads write with. Only they wait for a disk.
namespace xeyes {

using Json = nlohmann::ordered_json;

/// The usual CRC-32 (zip's, zlib's, `cksum -o 3`), eight bytes at a time. For damage, not against forgery.
class Crc32 {
 public:
  void add(std::span<const std::byte> bytes) noexcept;
  std::uint32_t value() const noexcept { return ~state_; }

 private:
  std::uint32_t state_ = 0xFFFFFFFF;
};
/// As the files have it: "0x0123abcd".
std::string crc_text(std::uint32_t crc);

/// `errno`, or this: the file was removed while it was being written.
inline constexpr int kGone = -1;
std::string reason(int error);

/// Writes what it can. How many bytes, and what stopped it, or 0.
std::pair<std::size_t, int> write_to(int fd, std::span<const std::byte> bytes) noexcept;
/// What a log writes with: `write_to`, or a test's own drive.
using Writes = std::pair<std::size_t, int> (*)(int fd, std::span<const std::byte> bytes) noexcept;
bool gone(int fd) noexcept;

/// A whole file at once: under another name first, so that nobody ever reads half of one. 0 or `errno`.
int write_json(const std::filesystem::path& path, const Json& json);

/// One retry a second, say, and not one a millisecond.
class Patience {
 public:
  explicit Patience(double retry_s) : retry_ns_(static_cast<std::int64_t>(retry_s * 1e9)) {}
  bool over() const noexcept { return real_clock().now() >= until_; }
  void begin() noexcept { until_ = real_clock().now() + retry_ns_; }
  std::int64_t retry_ns() const noexcept { return retry_ns_; }

 private:
  std::int64_t retry_ns_;
  std::int64_t until_ = 0;
};

/// A file that only grows: whole items from one thread, written by another. What was begun when the disk filled
/// is finished when there is room again, so every item lies where it belongs.
class Log {
 public:
  /// `item` is the bytes of one, or 0 for lines. Makes the file; throws `RecordError` if it is there.
  Log(const std::filesystem::path& folder, std::string name, std::size_t item, std::size_t room, double retry_s);
  /// Takes the file it made away again, unless it was told to keep it.
  ~Log();
  Log(const Log&) = delete;
  Log& operator=(const Log&) = delete;
  /// The recording has begun.
  void keep() noexcept { kept_ = true; }

  // The giving thread's.
  /// Whether there was room. All of it goes in, or nothing.
  bool put(std::span<const std::byte> bytes) noexcept;
  bool put(std::string_view line) noexcept { return put(std::as_bytes(std::span(line))); }

  /// Nothing more is put. Once what waits is written the file is synced and closed: a drive may hold room for a file that is open,
  /// and others need it (P57). The giving thread's, after its last `put`.
  void nothing_more() noexcept { nothing_more_.store(true, std::memory_order_release); }

  // The writing thread's.
  /// Writes some of what waits. Whether it did.
  bool pump() noexcept;
  /// Writes the rest, for as long as it goes, and closes the file.
  void finish() noexcept;

  /// For tests: what it writes with, before the writing thread begins.
  void writes_with(Writes writes) noexcept { writes_ = writes; }

  // Anyone's.
  const std::string& name() const noexcept { return name_; }
  int error() const noexcept { return error_; }
  /// Items in the file.
  std::uint64_t items() const noexcept { return gone_ ? 0 : done_.load(); }
  std::uint64_t lost() const noexcept;
  bool crowded() const noexcept { return owed() > ring_.size() / 2; }
  /// Bytes given and not yet written. The drive does not show them as taken until they are, and they will take their room.
  std::uint64_t owed() const noexcept {
    const std::uint64_t taken = taken_;  // first, so that the other can only be ahead of it
    return put_ - taken;
  }

  // Once the writing thread has ended.
  bool whole() const noexcept { return !gone_ && done_ == given_; }
  /// {"bytes": ..., "crc32": ...}
  Json sum() const;

 private:
  std::size_t write_some() noexcept;
  bool reopen() noexcept;
  void close_file() noexcept;

  const std::string name_;
  const std::filesystem::path path_;
  bool kept_ = false;
  const std::size_t item_;
  std::vector<std::byte> ring_;
  Descriptor file_;
  Writes writes_ = write_to;
  Patience patience_;
  Crc32 crc_;
  std::uint64_t bytes_ = 0;
  std::int64_t synced_ns_ = 0;
  bool unsynced_ = false;
  alignas(64) std::atomic<std::uint64_t> put_{0}, given_{0}, refused_{0};
  alignas(64) std::atomic<std::uint64_t> taken_{0}, done_{0};
  std::atomic<int> error_{0};
  std::atomic<bool> gone_{false}, finished_{false}, nothing_more_{false};
};

/// A thread that writes some logs until told that nothing more comes.
class LogWriter {
 public:
  LogWriter(std::vector<Log*> logs, const std::function<void()>& at_start);
  ~LogWriter() { finish(); }
  void finish() noexcept;

 private:
  std::atomic<bool> ending_{false};
  std::thread thread_;
};

/// What is to become of an image.
struct Fate {
  bool write = true;
  bool for_now = false;  ///< only until it is older than the last part that is kept
  std::uint32_t restarts = 0;  ///< of the pulse count
  std::int64_t at = 0;  ///< its place in the session, in pulses from the first row
  bool placed = true;   ///< false: `restarts` and `at` are those of the images beside it, for it belongs to no row
  /// Kept only for now where it lies, and for good besides in a file of its own (`left-every-0001.ximg`): one image so often
  /// that condensed video keeps whatever the eye does (`Setup::Condensed`).
  bool every = false;
};

/// One eye's video: images into memory, and by a thread of its own to files of a minute each, or less. Those that condensed
/// video keeps so often go to files of their own as well, `left-every-0001.ximg`, which are never let go.
class Video {
 public:
  struct Plan {
    std::filesystem::path folder;
    Eye eye = Eye::left;
    std::size_t pixels = 0;
    std::size_t places = 0;        ///< images in memory
    std::int64_t minute = 0;       ///< in pulses: a file's longest,
    std::int64_t for_now = 0;      ///< one's that is kept for now,
    std::int64_t last_part = 0;    ///< and how long that is kept
    double retry_s = 1;
    Json about;                    ///< the first lines of every file's description
    std::function<LabTime(std::int64_t)> lab;
    std::function<void()> at_thread_start;
    std::function<bool(Eye, std::uint64_t pulse)> refuse;  ///< `RecordLimits::refuse_video`
  };
  explicit Video(Plan plan);
  ~Video();

  // The receiving thread's.
  std::uint64_t put(const ImageHeader& header, std::span<const std::uint8_t> pixels) noexcept;

  // The deciding thread's, in order of place.
  /// The fate of the image at `place`, and of any before it of which nothing was said.
  void decide(std::uint64_t place, const Fate& fate) noexcept;
  /// Nothing more comes. What was left undecided has this fate, and `for_now` files are kept from `end` back.
  void end(const Fate& rest, std::int64_t end) noexcept;
  void join() noexcept;

  // Anyone's.
  Recorder::EyeCounts counts() const noexcept { return {images_, lost_}; }
  int error() const noexcept { return error_; }
  bool crowded() const noexcept { return held() > slots_.size() - slots_.size() / 8; }
  /// Bytes in memory that are still to go to the drive: every image held but those whose fate is not to be written. One of
  /// which nothing is decided yet may be written, and counts.
  std::uint64_t owed() const noexcept {
    const std::uint64_t dropped_freed = dropped_freed_;  // first, so that the other can only be ahead of it
    const std::uint64_t held_not = dropped_ - dropped_freed, all = held();
    return (all > held_not ? all - held_not : 0) * record_bytes_;
  }
  /// Once it has ended: whether every file has its description.
  bool whole() const noexcept;

 private:
  struct Slot {
    std::byte* record = nullptr;  // header and pixels, as they go to the file
    ImageHeader header;
    Fate fate;
    std::atomic<std::uint64_t> decided{0};  // its place + 1, once its fate is known
  };
  struct File {
    std::uint64_t number = 0;
    bool every = false;  // one of those kept so often
    bool for_now = false;
    std::uint32_t restarts = 0;
    std::int64_t first_at = 0, last_at = 0;
    std::uint64_t images = 0;
    Crc32 crc;
    ImageHeader first, last;
    std::optional<std::int64_t> ahead;  // the place in the session less the pulse: one number until the count starts over
    bool described = false;
  };

  std::uint64_t held() const noexcept {
    const std::uint64_t freed = freed_;  // first, so that the other can only be ahead of it
    return put_ - freed;
  }
  void run() noexcept;
  void write(const Slot& slot) noexcept;
  void write_every(const Slot& slot) noexcept;
  bool open_for(const Fate& fate) noexcept;
  /// `on_drive`: its bytes are synced before its description says what it holds; at the end of the recording (XY-061 for the others).
  void finish_file(bool on_drive = false) noexcept;
  void finish_every(bool on_drive = false) noexcept;
  bool synced(const File& file) noexcept;
  void describe(File& file) noexcept;
  void let_go(std::int64_t before) noexcept;
  void keep_the_end(std::int64_t from) noexcept;
  void cut_front(File& file, std::int64_t from) noexcept;
  void failed(int error) noexcept;
  std::filesystem::path path(const File& file, const char* ending) const;

  const Plan plan_;
  const std::size_t record_bytes_;
  std::vector<std::byte> memory_;
  std::vector<Slot> slots_;
  alignas(64) std::atomic<std::uint64_t> put_{0};
  alignas(64) std::atomic<std::uint64_t> freed_{0};
  std::uint64_t told_ = 0;  // the deciding thread's: places before this one have their fate
  std::atomic<std::uint64_t> dropped_{0}, dropped_freed_{0};  // images decided not to be written, and of those freed: for `owed`
  std::atomic<std::uint64_t> images_{0}, lost_{0};
  std::atomic<int> error_{0};
  std::atomic<bool> ending_{false};
  std::int64_t end_at_ = 0;

  // The writing thread's.
  Descriptor file_;
  bool open_ = false;
  File now_;
  std::vector<File> files_;  // finished, in order
  std::size_t for_now_files_ = 0;  // of those, kept only for now
  std::uint64_t numbers_ = 0;
  Descriptor every_file_;
  bool every_open_ = false;
  File every_;
  std::vector<File> everies_;  // finished, in order
  std::uint64_t every_numbers_ = 0;
  Patience patience_;
  std::int64_t looked_ns_ = 0;
  std::thread thread_;
};

}  // namespace xeyes
