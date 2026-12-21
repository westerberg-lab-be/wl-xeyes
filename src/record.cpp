#include "xeyes/record.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "held.hpp"
#include "path.hpp"
#include "record_files.hpp"
#include "record_row.hpp"
#include "setting_names.hpp"
#include "xeyes/version.hpp"

namespace xeyes {
namespace {

namespace fs = std::filesystem;
using live::Mark;

constexpr std::size_t kWords = 8192;             // on the way to the rows: over a second of them at 1000/s
constexpr std::size_t kNotes = 256;
constexpr std::size_t kExchanges = 1024;         // over a minute and a half of them
constexpr std::size_t kRowsRoom = 16 << 20;      // bytes of rows a slow disk may owe: 40 s of them at 1000/s
constexpr std::size_t kLinesRoom = 1 << 20;
constexpr std::size_t kExchangesRoom = 1 << 18;  // 11 minutes
constexpr std::size_t kPatchesRoom = 32 << 20;   // about 14 s
constexpr std::size_t kLatest = 256;             // how many rows later a measurement still finds its own
constexpr std::int64_t kTellNs = 1'000'000'000;  // the same trouble is written down at most this often
constexpr std::string_view kSpaceLow = "space_low";
constexpr auto kNap = std::chrono::milliseconds(2);

// On the way --------------------------------------------------------------------------------------------

using Counting = Recorder::Counting;
struct CameWord {
  Eye eye;
  ImageHeader header;
  std::uint64_t place;
  Counting counting;
};
struct MeasuredWord {
  Eye eye;
  ImageHeader header;
  Counting counting;
  Found found;
  live::EyeSample judged;
  Patches patches;
};
struct SampleWord {
  live::Sample sample;
  Counting counting;
  std::uint32_t settings;
  Recorder::SampleTimes times;
  Sent sent;
};
using Word = std::variant<CameWord, MeasuredWord, SampleWord>;

/// Text in memory of its own. What does not fit is refused, never cut.
template <std::size_t kSize>
struct Text {
  std::array<char, kSize> is;
  std::uint16_t size = 0;
  bool set(std::string_view text) noexcept {
    if (text.size() > kSize) return false;
    std::copy(text.begin(), text.end(), is.begin());
    size = static_cast<std::uint16_t>(text.size());
    return true;
  }
  std::string_view text() const noexcept { return {is.data(), size}; }
};

struct NoteWord {
  enum class Kind : std::uint8_t { event, setting, condense, stop_video, stop_patches } kind = Kind::event;
  Text<64> name;
  Text<400> why;  // in a setting: what it was
  Text<200> is;
  Text<64> who;
  double value = kNotFound;
  Eye eye = Eye::not_stated;
  std::optional<std::uint64_t> pulse;
  std::optional<std::uint32_t> number;  // of the settings
  std::optional<std::uint64_t> count;   // of an event that stands for several
  std::optional<std::uint32_t> start;   // the count its pulse is of (`Counting::start`), where the run is to be found from it
  std::int64_t at_ns = 0;
};

/// From any thread to one. Nobody waits: a giver takes a place by counting, and full, it is told so.
/// (Vyukov's bounded queue, from general practice.)
class Notes {
 public:
  Notes() : cells_(kNotes) {
    for (std::size_t k = 0; k < kNotes; ++k) cells_[k].turn.store(k, std::memory_order_relaxed);
  }
  bool put(const NoteWord& note) noexcept {
    std::size_t at = end_.load(std::memory_order_relaxed);
    for (;;) {
      Cell& cell = cells_[at % kNotes];
      const auto ahead = static_cast<std::ptrdiff_t>(cell.turn.load(std::memory_order_acquire)) - static_cast<std::ptrdiff_t>(at);
      if (ahead < 0) return false;
      if (ahead > 0) {
        at = end_.load(std::memory_order_relaxed);
      } else if (end_.compare_exchange_weak(at, at + 1, std::memory_order_relaxed)) {
        cell.note = note;
        cell.turn.store(at + 1, std::memory_order_release);
        return true;
      }
    }
  }
  bool take(NoteWord& note) noexcept {
    Cell& cell = cells_[begin_ % kNotes];
    if (cell.turn.load(std::memory_order_acquire) != begin_ + 1) return false;
    note = cell.note;
    cell.turn.store(begin_ + kNotes, std::memory_order_release);
    ++begin_;
    return true;
  }

 private:
  struct Cell {
    std::atomic<std::size_t> turn;
    NoteWord note;
  };
  std::vector<Cell> cells_;
  alignas(64) std::atomic<std::size_t> end_{0};
  alignas(64) std::size_t begin_ = 0;
};

// Rows --------------------------------------------------------------------------------------------------

float f32(double value) { return static_cast<float>(value); }

std::size_t index(Eye eye) noexcept { return eye == Eye::right ? 1 : 0; }
const char* name_of(Eye eye) noexcept { return eye == Eye::right ? "right" : "left"; }

bool all_good(const live::EyeSample& e) noexcept { return e.fine_mark == Mark::good && e.coarse_mark == Mark::good; }

/// A row that is not written yet: its eyes may still be measured, and the next blink may still reach it.
struct Open {
  Row row;
  std::array<Patches, 2> patches;
  std::array<std::array<double, 4>, 2> refused;  // P1 - P4 and pupil - P1 as found, whatever was sent
};

/// What the rows have to tell.
class RowsTell {
 public:
  virtual ~RowsTell() = default;
  virtual void write(Open& open) = 0;
  /// At that place in the session an eye has no good signal.
  virtual void lost(std::int64_t at) = 0;
  /// Everything up to that place has been told; its row is of the lab's clock's time `lab_ns`, if it has one.
  virtual void upto(std::int64_t at, std::uint64_t pulse, std::optional<std::int64_t> lab_ns) = 0;
  virtual void new_run(std::uint32_t run, std::uint64_t pulse, const char* why) = 0;
  /// These pulses of `run` get no row.
  virtual void absent(std::uint32_t run, std::uint64_t first, std::uint64_t last) = 0;
};

/// Joins what comes into one row a pulse, pulses rising by 1, and holds each for as long as it may change.
class Rows {
 public:
  Rows(double rate_hz, const RecordLimits& limits, LabClock lab, RowsTell& tell)
      : before_(pulses(limits.pad_before_ms / 1000, rate_hz)),
        after_(pulses(limits.pad_after_ms / 1000, rate_hz)),
        fill_(pulses(limits.fill_s, rate_hz)),
        lab_(std::move(lab)),
        tell_(tell) {}

  static std::uint64_t pulses(double seconds, double rate_hz) {
    return static_cast<std::uint64_t>(std::max(0.0, std::ceil(seconds * rate_hz - 1e-9)));
  }
  std::uint64_t held() const noexcept { return before_ + kLatest; }

  /// Whether there is a row for it; if so `at` is its place in the session.
  bool came(Eye eye, const ImageHeader& header, Counting counting, std::int64_t& at) {
    Open* open = row_of(counting, header.pulse);
    if (!open) return false;
    take(open->row, eye, header);
    at = place(header.pulse);
    return true;
  }

  bool measured(const MeasuredWord& m) {
    Open* open = row_of(m.counting, m.header.pulse);
    if (!open) return false;
    const std::size_t k = index(m.eye);
    take(open->row, m.eye, m.header);
    EyeRow& eye = open->row.eyes[k];
    eye.found = as_row(m.found);
    eye.judged_fine = m.judged.fine_mark, eye.judged_coarse = m.judged.coarse_mark;
    if (!no_patches_) open->patches[k] = m.patches;
    measured_to_ = std::max(measured_to_, m.header.pulse + 1);
    const Found& f = m.found;
    open->refused[k] = {f.p1[0] - f.p4[0], f.p1[1] - f.p4[1], f.pupil[0] - f.p1[0], f.pupil[1] - f.p1[1]};
    if (m.judged.fine_mark == Mark::blink) {
      const std::uint64_t from = m.header.pulse > before_ ? m.header.pulse - before_ : 0, to = m.header.pulse + after_;
      for (Open& one : rows_) {
        if (one.row.pulse >= from && one.row.pulse <= to) one.row.eyes[k].blink_padded = true;
      }
      padded_to_[k] = std::max(padded_to_[k], to + 1);
    }
    return true;
  }

  bool sample(const SampleWord& s) {
    Open* open = row_of(s.counting, s.sample.pulse);
    if (!open) return false;
    if (s.counting.run != run_) {
      // The pulses go on. Images of this one and of some after it have come already, while the run was the old one.
      run_ = s.counting.run;
      for (Open& one : rows_) {
        if (one.row.pulse >= s.sample.pulse) one.row.run = run_;
      }
      tell_.new_run(run_, s.sample.pulse, "the rig's clock turned out to be another");
    }
    Row& row = open->row;
    row.mid_ns = s.sample.mid_ns, row.mid_error_ns = s.sample.error_ns, row.sent_ns = s.times.sent_ns;
    row.sent_pc_ns = s.times.sent_pc_ns;
    if (s.times.middle) {
      row.mid_pc_ns = s.times.middle->ns;
      row.mid_pc_error_ns = static_cast<std::uint32_t>(std::clamp<std::int64_t>(s.times.middle->error_ns, 0, live::kErrorUnknown));
    }
    row.lab = lab_(s.times.at_ns);
    row.settings = settings_ = s.settings;
    row.gap = s.sample.gap, row.flags = s.sample.flags, row.barcode = s.sample.barcode, row.sent = s.sent;
    row.eyes[0].sent = s.sample.left, row.eyes[1].sent = s.sample.right;
    const std::uint64_t pulse = s.sample.pulse;
    for (; told_ < pulse; ++told_) tell_.lost(place(told_));  // no sample: both passed over, or none came
    if (!all_good(s.sample.left) || !all_good(s.sample.right)) tell_.lost(place(pulse));
    told_ = std::max(told_, pulse + 1);
    tell_.upto(place(pulse), pulse, row.lab.ns);
    return true;
  }

  void settings(std::uint32_t number) noexcept { settings_ = number; }

  /// No patches of what is measured from now on.
  void no_patches() noexcept { no_patches_ = true; }
  /// How many rows after the last one written the newest measurement's is, and one more.
  std::uint64_t measured_and_open() const noexcept { return measured_to_ > first_ ? measured_to_ - first_ : 0; }

  /// Whether the rows have not got near that pulse yet.
  bool far_ahead(Counting counting, std::uint64_t pulse) const noexcept {
    return counting.run != 0 && started_ && counting.start == start_ && pulse >= next() + kLatest;
  }
  /// Whether something of that count ends the one the rows are in.
  bool starts_over(Counting counting) const noexcept { return counting.run != 0 && started_ && counting.start != start_; }

  /// Writes every row there is. Nothing comes after.
  void finish() {
    while (!rows_.empty()) write_first();
  }
  /// The session's length, in pulses.
  std::int64_t end() const noexcept { return started_ ? place(next()) : 0; }
  std::uint32_t run() const noexcept { return run_; }
  /// The run of pulses of count `start`: this count's, or the one before's; none for a count the rows have not come to yet.
  std::optional<std::uint32_t> run_of(std::uint32_t start) const noexcept {
    if (started_ && start == start_) return run_;
    if (previous_ && start == previous_->first) return previous_->second;
    return std::nullopt;
  }
  /// Whether a count is ahead of the rows: none of its images has been told of yet.
  bool ahead_of(std::uint32_t start) const noexcept { return !started_ || start > start_; }
  std::uint32_t restarts() const noexcept { return restarts_; }
  std::uint64_t newest() const noexcept { return started_ && next() > 0 ? next() - 1 : 0; }

 private:
  std::int64_t place(std::uint64_t pulse) const noexcept { return static_cast<std::int64_t>(pulse) + ahead_; }
  std::uint64_t next() const noexcept { return first_ + rows_.size(); }

  Open* row_of(Counting counting, std::uint64_t pulse) {
    if (counting.run == 0) return nullptr;
    if (!started_ || counting.start != start_) {
      const std::int64_t at = end();
      const char* const why = started_ ? "the pulse count started over" : "the recording began";
      finish();
      if (started_) ++restarts_;
      if (started_) previous_ = {start_, run_};
      started_ = true, wrote_ = false, start_ = counting.start, run_ = counting.run, first_ = told_ = pulse;
      ahead_ = at - static_cast<std::int64_t>(pulse);
      padded_to_ = {};
      measured_to_ = 0;
      tell_.new_run(run_, pulse, why);
    }
    if (pulse < first_) {
      // One eye's first image may be told of after the other's, which came later.
      if (wrote_ || first_ - pulse > kLatest) return nullptr;
      if (told_ == first_) told_ = pulse;
      while (first_ > pulse) rows_.push_front(empty(--first_));
    }
    if (pulse >= next() && pulse - next() > fill_) {
      finish();
      tell_.absent(run_, first_, pulse - 1);
      tell_.lost(place(told_));
      tell_.lost(place(pulse) - 1);
      first_ = told_ = pulse;
    }
    while (pulse >= next()) rows_.push_back(empty(next()));
    while (rows_.size() > held() && rows_.front().row.pulse < pulse) write_first();
    return &rows_[pulse - first_];
  }

  Open empty(std::uint64_t pulse) const {
    Open out{};
    out.row.pulse = pulse, out.row.run = run_, out.row.restarts = restarts_;
    for (std::size_t k = 0; k < 2; ++k) {
      out.row.eyes[k].blink_padded = pulse < padded_to_[k];
      out.refused[k].fill(kNotFound);
    }
    return out;
  }

  static void take(Row& row, Eye side, const ImageHeader& header) {
    EyeRow& eye = row.eyes[index(side)];
    if (eye.came) return;
    eye.came = true, eye.header = header;
    eye.judged_fine = eye.judged_coarse = Mark::late;                                         // nobody has looked yet
    if (row.sent == Sent::none) eye.sent.fine_mark = eye.sent.coarse_mark = Mark::late;  // a sample has the last word
  }

  void write_first() {
    Open& open = rows_.front();
    Row& row = open.row;
    if (row.sent == Sent::none) {
      row.settings = settings_;
      without_sample(row);
    }
    for (std::size_t k = 0; k < 2; ++k) {
      EyeRow& eye = row.eyes[k];
      const auto& r = open.refused[k];
      if (eye.sent.fine_mark != Mark::good) eye.refused_fine = {f32(r[0]), f32(r[1])};
      if (eye.sent.coarse_mark != Mark::good) eye.refused_coarse = {f32(r[2]), f32(r[3])};
    }
    if (told_ <= row.pulse) {
      tell_.lost(place(row.pulse));
      told_ = row.pulse + 1;
      tell_.upto(place(row.pulse), row.pulse, row.lab.ns != 0 ? std::optional(row.lab.ns) : std::nullopt);
    }
    tell_.write(open);
    wrote_ = true;
    rows_.pop_front();
    ++first_;
  }

  /// No sample carried this pulse: what its images say, if any came, of when it was and of the line.
  void without_sample(Row& row) {
    std::int64_t first = 0;
    for (const EyeRow& eye : row.eyes) {
      if (!eye.came) continue;
      const ImageHeader& h = eye.header;
      if (h.arrived_ns != 0 && (first == 0 || h.arrived_ns < first)) first = h.arrived_ns;
      if (row.barcode == live::Barcode::unknown) row.barcode = h.barcode;
      else if (h.barcode != live::Barcode::unknown && h.barcode != row.barcode) row.barcode = live::Barcode::unknown;
    }
    if (first != 0) {
      row.lab = lab_(first);
      row.flags = live::kArrivalTime;
    }
  }

  const std::uint64_t before_, after_, fill_;
  const LabClock lab_;
  RowsTell& tell_;
  std::deque<Open> rows_;
  bool started_ = false, wrote_ = false, no_patches_ = false;
  std::uint32_t start_ = 0, run_ = 0, restarts_ = 0, settings_ = 0;
  std::optional<std::pair<std::uint32_t, std::uint32_t>> previous_;  // the count before this one, and its run
  std::uint64_t first_ = 0;  // the first open row's pulse
  std::uint64_t told_ = 0;   // the first pulse of this count whose loss, if it is one, is still to be told
  std::uint64_t measured_to_ = 0;  // after the newest pulse of this count that was measured
  std::int64_t ahead_ = 0;   // a pulse's place in the session, less the pulse
  std::array<std::uint64_t, 2> padded_to_{};
};

// The drives -------------------------------------------------------------------------------------------------

/// Looks at them now and then, on a thread of its own: a drive that stands still may keep whoever asks.
class Drives {
 public:
  Drives(std::array<std::string, 2> folders, const RecordLimits& limits, double look_s)
      : folders_(std::move(folders)), ask_(limits.free_bytes), look_ns_(static_cast<std::int64_t>(look_s * 1e9)) {
    look();
    thread_ = std::thread([this, at_start = limits.at_thread_start] {
      if (at_start) at_start();
      while (!over_) {
        stop_.wait(look_ns_);
        if (!over_) look();
      }
    });
  }
  ~Drives() { stop(); }
  /// Waits for a look that is under way, however long the drive takes: for the recorder's own thread.
  void stop() {
    if (!thread_.joinable()) return;
    over_ = true;
    stop_.call();
    thread_.join();
  }
  /// How often they were looked at.
  std::uint64_t looks() const noexcept { return looks_.load(std::memory_order_acquire); }
  double free(std::size_t which) const noexcept { return static_cast<double>(free_[which].load(std::memory_order_relaxed)); }

 private:
  void look() {
    for (std::size_t k = 0; k < 2; ++k) {
      const auto is = ask_ ? ask_(folders_[k]) : room_in(folders_[k]);
      if (is) free_[k] = *is;  // a folder that is gone is told of by whoever writes there
    }
    looks_.fetch_add(1, std::memory_order_release);
  }

  const std::array<std::string, 2> folders_;  // the storage's, the session's
  const std::function<std::optional<std::uint64_t>(const std::string&)> ask_;
  const std::int64_t look_ns_;
  std::array<std::atomic<std::uint64_t>, 2> free_{std::uint64_t{1} << 62, std::uint64_t{1} << 62};
  std::atomic<std::uint64_t> looks_{0};
  std::atomic<bool> over_{false};
  Wake stop_;
  std::thread thread_;
};

/// Whether two folders are on one drive.
bool together(const fs::path& one, const fs::path& other) {
  struct stat a, b;
  return ::stat(one.c_str(), &a) == 0 && ::stat(other.c_str(), &b) == 0 && a.st_dev == b.st_dev;
}

// Which images are kept -----------------------------------------------------------------------------------

/// Full: every one. Condensed: the first part, the last, and what lies near a blink or a lost stretch; and besides, whatever
/// the eye does, one image so often and a stretch of all once a minute (`Setup::Condensed`). The rest is written too, but
/// only for now, since nobody knows yet when the session ends.
///
/// **Neither of the last two is chosen by anything the tracker sees**, and both are the same pulses for both eyes: each is
/// a place in the session, which the rows give both eyes alike. The one so often is each place that is a whole number of
/// its period; the stretch begins at the first row in the first `audit_s` of each `audit_every_s` of the lab's clock whose
/// sample came. Deciding either is arithmetic on what is there already: nothing is allocated.
class Keeper {
 public:
  Keeper(double rate_hz, const RecordLimits& limits, const Setup::Condensed& rules, bool condensed, std::array<Video*, 2> videos)
      : start_(static_cast<std::int64_t>(Rows::pulses(limits.start_s, rate_hz))),
        around_(static_cast<std::int64_t>(Rows::pulses(limits.around_s, rate_hz))),
        every_(every_pulses(rules, rate_hz)),
        audit_(rules.audit_every_s > 0 ? static_cast<std::int64_t>(Rows::pulses(rules.audit_s, rate_hz)) : 0),
        audit_ns_(static_cast<std::int64_t>(std::llround(rules.audit_s * 1e9))),
        audit_every_ns_(static_cast<std::int64_t>(std::llround(rules.audit_every_s * 1e9))),
        condensed_(condensed),
        videos_(videos) {}

  /// The period of the images kept whatever the eye does, in pulses; 0 none.
  static std::int64_t every_pulses(const Setup::Condensed& rules, double rate_hz) {
    if (!(rules.every_ms > 0)) return 0;
    return std::max<std::int64_t>(1, std::llround(rules.every_ms / 1000 * rate_hz));
  }

  void image(Eye eye, std::uint64_t place, std::int64_t at, std::uint32_t restarts, bool placed) {
    if (place == Recorder::kNoPlace) return;
    const std::size_t k = index(eye);
    newest_[k] = {true, false, restarts, at, placed};
    if (!condensed_ || stopped_) return videos_[k]->decide(place, {!stopped_, false, restarts, at, placed});
    waiting_[k].push_back({place, newest_[k]});
  }
  /// An image of no row: it goes where the images beside it go.
  void stray(Eye eye, std::uint64_t place) {
    const Fate& near = newest_[index(eye)];
    image(eye, place, near.at, near.restarts, false);
  }
  void lost(std::int64_t at) { lost_.insert(std::upper_bound(lost_.begin(), lost_.end(), at), at); }
  /// Whether a stretch kept for an audit begins at this place.
  bool upto(std::int64_t at, std::optional<std::int64_t> lab_ns) {
    const bool begun = audit(at, lab_ns);
    decide(at - around_);
    // Nothing behind this can matter to an image still to come.
    while (!lost_.empty() && lost_.front() < at - 4 * around_ - static_cast<std::int64_t>(kLatest)) lost_.pop_front();
    return begun;
  }
  bool condensed() const noexcept { return condensed_; }
  void condense() noexcept { condensed_ = true; }
  /// The video ends here, and so its last part is the one before this.
  void stop() {
    if (stopped_) return;
    decide(std::numeric_limits<std::int64_t>::max());
    stopped_ = true;
    stopped_at_ = std::max(newest_[0].at, newest_[1].at) + 1;
  }
  void end(std::int64_t at) {
    decide(std::numeric_limits<std::int64_t>::max());
    if (stopped_) at = stopped_at_;
    for (std::size_t k = 0; k < 2; ++k) videos_[k]->end({!stopped_, false, newest_[k].restarts, newest_[k].at, false}, at);
  }
  std::int64_t audit_places() const noexcept { return audit_; }
  std::int64_t every() const noexcept { return every_; }

 private:
  struct Waiting {
    std::uint64_t place;
    Fate fate;
  };
  bool audit(std::int64_t at, std::optional<std::int64_t> lab) {
    if (!lab || !condensed_ || stopped_ || audit_ == 0 || at < audits_[0].to) return false;
    const std::int64_t lab_ns = *lab;
    const std::int64_t minute = lab_ns / audit_every_ns_ - (lab_ns % audit_every_ns_ < 0 ? 1 : 0);
    if (lab_ns - minute * audit_every_ns_ >= audit_ns_ || minute == minute_) return false;
    minute_ = minute;
    audits_[1] = audits_[0];  // an image that comes late may still belong to the one before
    audits_[0] = {at, at + audit_};
    return true;
  }
  bool audited(std::int64_t at) const noexcept {
    return std::any_of(audits_.begin(), audits_.end(), [&](const Stretch& s) { return at >= s.from && at < s.to; });
  }
  void decide(std::int64_t to) {
    for (std::size_t k = 0; k < 2; ++k) {
      while (!waiting_[k].empty() && waiting_[k].front().fate.at <= to) {
        Waiting& one = waiting_[k].front();
        const std::int64_t at = one.fate.at;
        const auto near = std::lower_bound(lost_.begin(), lost_.end(), at - around_);
        one.fate.for_now = at >= start_ && (near == lost_.end() || *near > at + around_) && !(one.fate.placed && audited(at));
        // Kept besides the rest, and in files of their own: those kept only for now stay whole.
        one.fate.every = one.fate.for_now && one.fate.placed && every_ > 0 && at % every_ == 0;
        videos_[k]->decide(one.place, one.fate);
        waiting_[k].pop_front();
      }
    }
  }

  struct Stretch {
    std::int64_t from = 0, to = 0;  // places in the session; `to` the first after it
  };
  const std::int64_t start_, around_, every_, audit_, audit_ns_, audit_every_ns_;
  bool condensed_, stopped_ = false;
  std::int64_t stopped_at_ = 0;
  std::array<Video*, 2> videos_;
  std::array<Fate, 2> newest_{};
  std::array<std::deque<Waiting>, 2> waiting_;
  std::deque<std::int64_t> lost_;  // places in the session, rising
  std::array<Stretch, 2> audits_{};  // the newest first
  std::int64_t minute_ = std::numeric_limits<std::int64_t>::min();  // of the lab's clock, of the newest stretch
};

// What live.json says --------------------------------------------------------------------------------------

/// Lists the columns of a row, with where each lies in it.
class Describe {
 public:
  void operator()(std::string_view eye, const Column& column, const auto& value) {
    Json one{{"name", std::string(eye) + std::string(column.name)}};
    add(one, value);
    one["offset"] = offset_;
    one["unit"] = column.unit.empty() ? Json(nullptr) : Json(column.unit);
    one["clock"] = column.clock.empty() ? Json(nullptr) : Json(column.clock);
    one["means"] = column.means;
    columns_.push_back(std::move(one));
    offset_ += sizeof(value);
  }
  Json done() { return std::move(columns_); }

 private:
  template <class T>
  static std::string type() {
    if constexpr (std::is_enum_v<T>) {
      return type<std::underlying_type_t<T>>();
    } else {
      return (std::is_floating_point_v<T> ? "f" : std::is_signed_v<T> ? "i" : "u") + std::to_string(8 * sizeof(T));
    }
  }
  template <class T>
  static void add(Json& one, const T&) {
    one["type"] = type<T>();
  }
  template <class T, std::size_t N>
  static void add(Json& one, const std::array<T, N>&) {
    one["type"] = type<T>();
    one["shape"] = N == kPatch * kPatch ? Json::array({kPatch, kPatch}) : Json::array({N});
  }
  std::size_t offset_ = 0;
  Json columns_ = Json::array();
};

template <class R>
Json described(const std::string& file) {
  Describe describe;
  columns(describe, R{});
  return {{"file", file}, {"bytes", bytes_of_row<R>()}, {"columns", describe.done()}};
}

Json camera_of(const CameraFacts& c) {
  const auto& delay = c.image_delay;
  return {{"name", c.name}, {"width_px", c.width}, {"height_px", c.height}, {"pixel_um", c.pixel_um},
          {"um_per_px", c.um_per_px}, {"rate_hz", c.rate_hz}, {"exposure_ms", c.exposure_ms}, {"bits", c.bits}, {"pixel_format", name_of(c.pixel_format)},
          {"read_noise_e", c.read_noise_e}, {"well_e", c.well_e}, {"dn_per_e", c.dn_per_e}, {"qe_850", c.qe_850},
          {"camera_below_deg", c.camera_below_deg}, {"lamp_below_deg", c.lamp_below_deg},
          {"image_delay_ms", delay ? Json{static_cast<double>(delay->least_ns) / 1e6, static_cast<double>(delay->most_ns) / 1e6} : Json(nullptr)}};
}

Json eye_of(const Setup::OneEye& eye) {
  Settings find = eye.find;
  Limits judge = eye.judge;
  Json settings = Json::object();
  for (const auto& [name, numbers] : setting_names(find, judge)) {
    if (numbers.size() == 1) {
      settings[name] = numbers[0](nullptr);
    } else {
      for (const Number& number : numbers) settings[name].push_back(number(nullptr));
    }
  }
  return {{"camera", camera_of(eye.camera)}, {"settings", settings}};
}

/// How wide a patch is, in mm at the eye: the same pixels cover less on a finer camera.
double patch_mm(const CameraFacts& camera) { return kPatch * camera.um_per_px / 1000; }

Json or_null(const auto& value) { return value ? Json(*value) : Json(nullptr); }
Json text_or_null(const std::string& text) { return text.empty() ? Json(nullptr) : Json(text); }

Json program_of(const Program& p) {
  Json libraries = Json::object();
  for (const auto& [name, version] : p.libraries) libraries[name] = version;
  return {{"name", p.name}, {"version", p.version}, {"commit", or_null(p.commit)}, {"dirty", or_null(p.dirty)},
          {"build", {{"type", p.build_type}, {"compiler", p.compiler}, {"sanitizers", text_or_null(p.sanitizers)}}},
          {"libraries", libraries}, {"system", text_or_null(p.system)}};
}

/// What a camera said of itself, as `docs/contracts/xeyes-files.md` lists it.
Json camera_read(const CameraReport& r) {
  Json repaired = nullptr;
  if (r.repaired_pixels) {
    repaired = Json::array();
    for (const auto& at : *r.repaired_pixels) repaired.push_back(at);
  }
  Json features = Json::object();
  for (const auto& [name, value] : r.features) features[name] = value;
  return {{"read", r.read},
          {"maker", or_null(r.maker)}, {"model", or_null(r.model)}, {"serial", or_null(r.serial)}, {"firmware", or_null(r.firmware)},
          {"gain_mode", or_null(r.gain_mode)}, {"gain_db", or_null(r.gain_db)}, {"black_level", or_null(r.black_level)},
          {"pixel_format", or_null(r.pixel_format)}, {"bits", or_null(r.bits)},
          {"roi", r.roi ? Json{{"x", (*r.roi)[0]}, {"y", (*r.roi)[1]}, {"width", (*r.roi)[2]}, {"height", (*r.roi)[3]}} : Json(nullptr)},
          {"binning", or_null(r.binning)}, {"flip_x", or_null(r.flip_x)}, {"flip_y", or_null(r.flip_y)},
          {"trigger", {{"source", or_null(r.trigger_source)}, {"edge", or_null(r.trigger_edge)}, {"delay_ns", or_null(r.trigger_delay_ns)}}},
          {"exposure_mode", or_null(r.exposure_mode)},
          {"pixel_repair", or_null(r.pixel_repair)}, {"repaired_pixels", repaired}, {"corrections", or_null(r.corrections)},
          {"lines", {{"barcode_bit", or_null(r.barcode_bit)}, {"exposure_out", or_null(r.exposure_out)}, {"feeds_sync_box", or_null(r.feeds_sync_box)}}},
          {"time_stamp", {{"marks", or_null(r.time_stamp_marks)}, {"error_ns", or_null(r.time_stamp_error_ns)}}},
          {"features", features}};
}

Json facts_of(const std::optional<Facts>& facts) {
  if (!facts) return nullptr;
  Json out = Json::object();
  for (const auto& [name, fact] : *facts) std::visit([&, &name = name](const auto& value) { out[name] = value; }, fact);
  return out;
}

/// The kernel's own word on which boot this is, so that this PC's times of two recordings around a restart of it are not compared.
Json boot_id() {
  std::ifstream in("/proc/sys/kernel/random/boot_id");
  std::string id;
  return std::getline(in, id) && !id.empty() ? Json(id) : Json(nullptr);
}

std::string drawn_at_random() {
  std::random_device random;
  std::array<char, 17> text;
  std::snprintf(text.data(), text.size(), "%08x%08x", random(), random());
  return text.data();
}

[[noreturn]] void no(const std::string& why) { throw RecordError(why); }

/// The session's folder in both places, neither made; or why there can be none.
std::pair<fs::path, fs::path> folders(const Places& p) {
  if (p.session.empty()) no("no folder for the session's rows");
  if (p.storage_name.empty() || p.storage_root.empty() || p.storage_path.empty()) {
    no("no place for video and patches: the storage root's name, where it is, and this session's folder under it");
  }
  const fs::path under(p.storage_path), root(p.storage_root), session(p.session);
  if (under.is_absolute() || std::find(under.begin(), under.end(), "..") != under.end()) {
    no(p.storage_path + ": not a folder under the storage root");
  }
  if (!fs::is_directory(root)) no(p.storage_root + ": the storage root is not there");
  const fs::path storage = root / under;
  // What archives a session copies every file in its whole folder, and video is not for that.
  const fs::path whole = fs::weakly_canonical(fs::absolute(session)).parent_path(), far = fs::weakly_canonical(storage);
  if (std::mismatch(whole.begin(), whole.end(), far.begin(), far.end()).first == whole.end()) {
    no(p.storage_path + ": video and patches may not lie in the session's own folder");
  }
  return {session, storage};
}

/// 12 for "12"; 0 for what is no recording's name.
std::uint32_t number_of(const std::string& name) {
  const bool is = !name.empty() && name.size() <= 9 && name[0] != '0' && std::all_of(name.begin(), name.end(), [](char c) { return c >= '0' && c <= '9'; });
  return is ? static_cast<std::uint32_t>(std::stoul(name)) : 0;
}

/// The highest number a recording has there, and 0 for none. **They must be this session's:** what `about` in the newest one says.
std::uint32_t highest(const fs::path& folder, const char* about, const std::string& session) {
  if (!fs::exists(folder)) return 0;
  if (!fs::is_directory(folder)) no(folder.string() + ": there, and not a folder");
  if (fs::exists(folder / about)) no(folder.string() + ": a recording lies there itself, and not in a folder with a number");
  std::uint32_t out = 0;
  for (const fs::directory_entry& one : fs::directory_iterator(folder)) out = std::max(out, number_of(one.path().filename().string()));
  if (out == 0) return 0;
  std::ifstream file(folder / std::to_string(out) / about);
  const Json said = Json::parse(file, nullptr, false);
  if (!said.is_object()) return out;  // killed before it was written
  if (const Json its = said.value("session", Json(nullptr)); its != text_or_null(session)) {
    no(folder.string() + ": the recordings there are of " + (its.is_string() ? "session " + its.get<std::string>() : "no session that they name"));
  }
  return out;
}

/// Both folders of one recording, made. **Unless the recording begins, what was made is taken away again**, and only that: an empty folder, or one that was
/// there before, is nobody's recording, and would keep the next try out.
class Folders {
 public:
  explicit Folders(const Places& places) {
    try {
      number = places.number != 0 ? places.number : next_recording(places);
      const auto [all, far] = folders(places);
      session = all / std::to_string(number), storage = far / std::to_string(number);
      make(session);
      make(storage);
      make(storage / "video");
    } catch (const fs::filesystem_error& e) {
      undo();
      throw RecordError(e.what());
    } catch (...) {
      undo();
      throw;
    }
  }
  ~Folders() {
    if (!kept_) undo();
  }
  Folders(const Folders&) = delete;
  Folders& operator=(const Folders&) = delete;
  void keep() noexcept { kept_ = true; }

  std::uint32_t number = 0;
  fs::path session, storage;

 private:
  void make(const fs::path& folder) {
    if (fs::exists(folder)) no(folder.string() + ": something is there already, and a recording is never written twice");
    const std::size_t before = made_.size();
    for (fs::path at = folder; !at.empty() && !fs::exists(at); at = at.parent_path()) made_.push_back(at);
    std::reverse(made_.begin() + static_cast<std::ptrdiff_t>(before), made_.end());  // the outermost first
    fs::create_directories(folder);
  }
  void undo() noexcept {
    std::error_code ignored;
    for (; !made_.empty(); made_.pop_back()) fs::remove(made_.back(), ignored);  // which removes no folder that holds anything
  }

  std::vector<fs::path> made_;
  bool kept_ = false;
};

}  // namespace

std::uint32_t next_recording(const Places& places) {
  try {
    const auto [session, storage] = folders(places);
    return std::max(highest(session, "live.json", places.session_id), highest(storage, "storage.json", places.session_id)) + 1;
  } catch (const fs::filesystem_error& e) {
    throw RecordError(e.what());
  }
}

void cut(Patches& out, std::span<const std::uint8_t> pixels, const ImageHeader& header, const Found& found) noexcept {
  out.p1.at = out.p4.at = {-1, -1};
  const int width = header.width, height = header.height;
  if (width < kPatch || height < kPatch || pixels.size() != pixel_bytes(header)) return;
  for (const auto& [patch, at] : {std::pair{&out.p1, &found.p1}, {&out.p4, &found.p4}}) {
    const auto [x, y] = *at;
    if (!(x >= 0 && x < width && y >= 0 && y < height)) continue;
    // Its pixel 12 is the nearest to the place found.
    const int left = std::clamp(static_cast<int>(std::lround(x)) - kPatch / 2, 0, width - kPatch);
    const int top = std::clamp(static_cast<int>(std::lround(y)) - kPatch / 2, 0, height - kPatch);
    patch->at = {static_cast<std::int16_t>(left), static_cast<std::int16_t>(top)};
    for (int row = 0; row < kPatch; ++row) {
      const auto first = static_cast<std::size_t>(top + row) * static_cast<std::size_t>(width) + static_cast<std::size_t>(left);
      for (std::size_t k = 0; k < kPatch; ++k) patch->pixels[static_cast<std::size_t>(row * kPatch) + k] = pixel_value(pixels, header.format, first + k);
    }
  }
}

void cut(Patches& out, std::span<const std::uint8_t> pixels, int width, int height, const Found& found) noexcept {
  ImageHeader header;
  header.width = static_cast<std::uint16_t>(std::clamp(width, 0, 0xFFFF)), header.height = static_cast<std::uint16_t>(std::clamp(height, 0, 0xFFFF));
  cut(out, pixels, header, found);
}

/// Whether either camera sends more than 8 bits a pixel, and so the patches keep 16.
bool deep(const Setup& setup) noexcept {
  return std::any_of(setup.eyes.begin(), setup.eyes.end(), [](const Setup::OneEye& eye) { return eye.camera.pixel_format != PixelFormat::mono8; });
}
std::size_t patch_bytes_of(const Setup& setup) { return deep(setup) ? bytes_of_row<DeepPatchRow>() : bytes_of_row<PatchRow>(); }

/// Of full video, what condensed keeps whatever the eye does: one image in so many, and a stretch in each so long.
double condensed_more(const Setup& setup) {
  const std::int64_t every = Keeper::every_pulses(setup.condensed, setup.eyes[0].camera.rate_hz);
  const Setup::Condensed& c = setup.condensed;
  return (every > 0 ? 1.0 / static_cast<double>(every) : 0.0) + (c.audit_every_s > 0 ? c.audit_s / c.audit_every_s : 0.0);
}

Space::Needs needs_of(const Setup& setup, const RecordLimits& limits) {
  const double rate_hz = setup.eyes[0].camera.rate_hz;
  const auto image = [&](std::size_t k) {
    const CameraFacts& c = setup.eyes[k].camera;
    return static_cast<double>(kImageHeaderBytes + pixel_bytes(static_cast<std::uint16_t>(c.width), static_cast<std::uint16_t>(c.height), c.pixel_format));
  };
  const double video = (image(0) + image(1)) * rate_hz;
  return {.video = video,
          .patches = static_cast<double>(patch_bytes_of(setup)) * rate_hz,
          .rows = static_cast<double>(bytes_of_row<Row>()) * rate_hz,
          .for_now = video * (limits.end_s + 2 * limits.for_now_s),
          .condensed_more = condensed_more(setup)};
}

// The recorder ----------------------------------------------------------------------------------------------

struct Recorder::Work final : RowsTell {
  Work(const Places& places, const Setup& setup, Keep keep, RecordLimits given, Clock& its_clock, LabClock its_lab, Hardware its_hardware)
      : limits(std::move(given)),
        hardware(std::move(its_hardware)),
        clock(its_clock),
        lab(its_lab ? std::move(its_lab) : lab_time(its_clock)),
        rate_hz(setup.eyes[0].camera.rate_hz),
        folder(places),
        root_held(held_by_recorder(places.storage_root)),
        held(held_by_recorder(folder.storage)),
        id(drawn_at_random()),
        deep_patches(deep(setup)),
        live_bin(folder.session, "live.bin", bytes_of_row<Row>(), kRowsRoom, limits.retry_s),
        events(folder.session, "events.jsonl", 0, kLinesRoom, limits.retry_s),
        settings(folder.session, "settings.jsonl", 0, kLinesRoom, limits.retry_s),
        exchanges(folder.session, "exchanges.bin", bytes_of_row<ExchangeRow>(), kExchangesRoom, limits.retry_s),
        patches(folder.storage, "patches.bin", patch_bytes_of(setup), kPatchesRoom, limits.retry_s),
        left(plan(Eye::left, setup)),
        right(plan(Eye::right, setup)),
        rows(rate_hz, limits, lab, *this),
        keeper(rate_hz, limits, setup.condensed, keep == Keep::condensed, {&left, &right}),
        space_limits(setup.space),
        needs(needed(setup)),
        lab_clock_every_ns(std::llround(setup.lab_clock_every_s * 1e9)),
        temperature_every_ns(std::llround(setup.temperature_every_s * 1e9)),
        condensed_ns(keep == Keep::condensed ? clock.now() : kNotYet),
        drives({folder.storage.string(), folder.session.string()}, limits, setup.space.look_s) {
    try {
      describe(places, setup, keep);
    } catch (...) {  // both folders' logs were made by this recorder, so nobody else has these names in them
      std::error_code ignored;
      for (const fs::path& one : {folder.session / "live.json", folder.storage / "storage.json"}) {
        fs::remove(one, ignored);
        fs::remove(fs::path(one) += ".part", ignored);
      }
      throw;
    }
    rows.settings(setup.number);
    session_files.emplace(std::vector<Log*>{&live_bin, &events, &settings, &exchanges}, limits.at_thread_start);
    storage_files.emplace(std::vector<Log*>{&patches}, limits.at_thread_start);
    thread = std::thread([this] { run(); });
    folder.keep();
    for (Log* const log : {&live_bin, &events, &settings, &exchanges, &patches}) log->keep();
  }

  Video::Plan plan(Eye eye, const Setup& setup) const {
    const CameraFacts& camera = setup.eyes[index(eye)].camera;
    const auto pulses = [&](double s) { return std::max<std::int64_t>(1, static_cast<std::int64_t>(Rows::pulses(s, rate_hz))); };
    Video::Plan out;
    out.folder = folder.storage / "video";
    out.eye = eye;
    out.pixels = pixel_bytes(static_cast<std::uint16_t>(camera.width), static_cast<std::uint16_t>(camera.height), camera.pixel_format);
    // An image may have to wait for the row that says whether it is near a loss; beyond that, for the drive.
    const std::size_t waits = static_cast<std::size_t>(pulses(limits.around_s)) + static_cast<std::size_t>(pulses(limits.pad_before_ms / 1000)) + kLatest + 64;
    out.places = std::max(static_cast<std::size_t>(pulses(limits.images_s)), waits * 8 / 7 + 8);
    out.minute = pulses(limits.minute_s);
    out.for_now = pulses(limits.for_now_s);
    out.last_part = pulses(limits.end_s);
    out.retry_s = limits.retry_s;
    out.about = {{"format", "xeyes-video"}, {"version", 1}, {"recording", id}};
    out.lab = lab;
    out.at_thread_start = limits.at_thread_start;
    out.refuse = limits.refuse_video;
    return out;
  }

  Space::Needs needed(const Setup& setup) const {
    Space::Needs out = needs_of(setup, limits);
    out.one_drive = together(folder.session, folder.storage);
    return out;
  }
  /// From any thread. What is given and not yet written counts as taken: the drive shows it only once it is written, and a step
  /// decided before then on the room it seems to leave finds that room gone (P56).
  Space space() const noexcept {
    const auto owed = [](const auto&... all) { return (0.0 + ... + static_cast<double>(all.owed())); };
    const double on_storage = owed(patches, left, right), on_session = owed(live_bin, events, settings, exchanges);
    const double one = needs.one_drive ? 1 : 0;
    Space out{.needs = needs, .limits = space_limits, .storage_bytes = std::max(0.0, drives.free(0) - on_storage - one * on_session),
              .session_bytes = std::max(0.0, drives.free(1) - on_session - one * on_storage)};
    const std::int64_t since = condensed_ns;
    if (since != kNotYet) out.for_now_there = needs.video * static_cast<double>(clock.now() - since) / 1e9;
    out.state = std::max(given_up.load(), out.calls_for(since == kNotYet ? Keep::full : Keep::condensed));
    return out;
  }

  void describe(const Places& places, const Setup& setup, Keep keep) {
    const LabTime now = lab(clock.now());
    const Json where{{"root", places.storage_name}, {"path", (fs::path(places.storage_path) / std::to_string(folder.number)).generic_string()}};
    const Json program = program_of(xeyes::program());
    about = {
        {"format", "xeyes-files"},
        {"version", 1},
        {"recording", id},
        {"session", text_or_null(places.session_id)},
        {"animal", text_or_null(places.animal)},
        {"number", folder.number},
        {"program", program},
        {"opened_lab_ns", now.ns},
        {"rate_hz", rate_hz},
        {"setup", setup.setup},
        {"optical_setup", optical_setup(setup)},
        {"settings_number", setup.number},
        {"viewing", text_or_null(places.viewing)},
        {"byte_order", "little"},
        {"rows", described<Row>("live.bin")},
        {"exchanges", described<ExchangeRow>("exchanges.bin")},
        {"marks", {"good", "blink", "P1 lost", "P4 lost", "pupil lost", "late", "not believable", "no image"}},
        {"clocks",
         {{"rig", "the clock of the PC that runs the task, as the samples carry it; until that PC first answers, this PC's own. sample_flags says when it may be trusted"},
          {"pc", "this PC's, which only counts up: for differences. CLOCK_MONOTONIC on Linux, which the time service slews; never across a restart of the PC (pc_boot)"},
          {"lab", "ns since 1970-01-01 UTC"},
          {"camera", "each camera's own: only differences within one eye mean anything"}}},
        {"pc_boot", boot_id()},
        {"barcode",
         {{"line_bit", or_null(setup.barcode.line_bit)},
          {"inverted", or_null(setup.barcode.inverted)},
          {"protocol", or_null(setup.barcode.protocol)},
          {"read_at", setup.barcode.read_at ? Json{{"ns", setup.barcode.read_at->ns}, {"error_ns", setup.barcode.read_at->error_ns}} : Json(nullptr)}}},
        {"blink_pad", {{"before_ms", limits.pad_before_ms}, {"after_ms", limits.pad_after_ms}}},
        {"longest_filled_s", limits.fill_s},
        {"storage", where},
        {"video",
         {{"kept", keep == Keep::full ? "full" : "condensed"},
          {"condensed", {{"start_s", limits.start_s}, {"end_s", limits.end_s}, {"around_s", limits.around_s},
                         {"every_ms", setup.condensed.every_ms}, {"every_pulses", keeper.every()},
                         {"audit_s", setup.condensed.audit_s}, {"audit_every_s", setup.condensed.audit_every_s},
                         {"audit_pulses", keeper.audit_places()}}},
          {"minute_s", limits.minute_s}}},
        {"space",
         {{"warn_hours", space_limits.warn_hours},
          {"condense_minutes", space_limits.condense_minutes},
          {"patches_hours", space_limits.patches_hours},
          {"rows_hours", space_limits.rows_hours},
          {"condensed_part", space_limits.condensed_part}, {"condensed_more", needs.condensed_more}}},
        {"eyes", {{"left", eye_of(setup.eyes[0])}, {"right", eye_of(setup.eyes[1])}}},
        {"lamp", facts_of(setup.lamp)},
        {"motors", {{"positions", nullptr}, {"why", "no slide reports where it is (XY-004)"}}},
        {"eye_box", nullptr},
        {"closed", nullptr},
    };
    for (std::size_t k = 0; k < 2; ++k) {
      Json& eye = about["eyes"][k == 0 ? "left" : "right"];
      eye["side"] = "the animal's own";
      eye["camera_read"] = camera_read(hardware.cameras[k]);
      eye["optics"] = facts_of(setup.eyes[k].optics);
      eye["patch_mm"] = patch_mm(setup.eyes[k].camera);
    }
    const BoxReport box = hardware.box ? hardware.box->report() : NoEyeBox().report();
    about["eye_box"] = {{"read", box.read}, {"maker", or_null(box.maker)}, {"model", or_null(box.model)}, {"serial", or_null(box.serial)},
                        {"firmware", or_null(box.firmware)}};
    stored = {{"format", "xeyes-storage"}, {"version", 1},          {"recording", id},
              {"session", text_or_null(places.session_id)}, {"number", folder.number},
              {"program", program},        {"opened_lab_ns", now.ns}, {"byte_order", "little"},
              {"patches", deep_patches ? described<DeepPatchRow>("patches.bin") : described<PatchRow>("patches.bin")}, {"closed", nullptr}};
    stored["patches"]["bits"] = {{"left", setup.eyes[0].camera.bits}, {"right", setup.eyes[1].camera.bits}};
    for (const auto& [path, json] : {std::pair{folder.storage / "storage.json", &stored}, {folder.session / "live.json", &about}}) {
      if (const int error = write_json(path, *json)) throw RecordError(path.filename().string() + ": " + reason(error));
    }
  }

  ~Work() override {
    closing.store(true, std::memory_order_release);
    if (thread.joinable()) thread.join();
  }

  /// A word for the events or the settings, from any thread. Too long for its place, it is refused whole.
  bool hand_over(NoteWord& note, bool fits) noexcept {
    if (note.at_ns == 0) note.at_ns = clock.now();
    if (fits && !closing.load(std::memory_order_relaxed) && notes.put(note)) return true;
    ++notes_refused;
    return false;
  }

  // The recorder's own thread -------------------------------------------------------------------------------

  void run() noexcept {
    if (limits.at_thread_start) limits.at_thread_start();
    const Space room = space();
    tell_event({{"event", "opened"}, {"video", keeper.condensed() ? "condensed" : "full"},
                {"hours_left", {{"full", room.hours_left(Keep::full)}, {"condensed", room.hours_left(Keep::condensed)}}}});
    mind_the_lab_clock();
    for (const Hardware::Moved& one : hardware.moved) {
      Json line{{"event", "motors"}, {"slide", one.slide}, {"um", one.um}, {"who", one.who}, {"moved_lab_ns", one.lab_ns}};
      tell_event(line);
    }
    mind_the_heat();
    mind_the_box();
    for (;;) {
      const bool last = closing.load(std::memory_order_acquire);  // before looking, so nothing is left
      bool busy = take_words();
      busy = take_exchanges() || busy;
      busy = take_notes() || busy;
      const std::int64_t now = real_clock().now();
      mind_the_space();
      tell_errors();
      if (now - told_ns >= kTellNs) told_ns = now, tell_losses();
      if (const std::int64_t its = clock.now(); its - lab_clock_looked_ns >= kTellNs) mind_the_lab_clock();
      if (const std::int64_t its = clock.now(); its - heat_said_ns >= std::max(temperature_every_ns, kTellNs)) mind_the_heat();
      if (const std::int64_t its = clock.now(); its - box_said_ns >= kTellNs) mind_the_box();
      if (last && !busy) break;
      if (!busy) std::this_thread::sleep_for(kNap);
    }
    finish();
    drives.stop();  // here, so that whoever owns the recorder never waits for a drive
    ended.store(true, std::memory_order_release);
    for_owner.call();
  }

  /// Says how the lab's clock stands: at first, when it turns from synchronized to not or back, and every minute.
  void mind_the_lab_clock() {
    const std::int64_t now = lab_clock_looked_ns = clock.now();
    const LabClockState is = limits.lab_clock ? limits.lab_clock() : lab_clock_state();
    lab_most_ns = is.is == LabClockState::Is::synchronized ? is.most_ns : std::nullopt;  // for each row's lab_error_ns
    if (lab_clock_said_ns && is.is == lab_clock_was && now - *lab_clock_said_ns < lab_clock_every_ns) return;
    lab_clock_said_ns = now, lab_clock_was = is.is;
    constexpr std::array kWords{"unknown", "synchronized", "not synchronized"};
    tell_event({{"event", "lab_clock"}, {"state", kWords[static_cast<std::size_t>(is.is)]}, {"offset_ns", or_null(is.offset_ns)},
                {"error_ns", or_null(is.error_ns)}, {"most_ns", or_null(is.most_ns)}}, now);
  }

  /// How warm each camera and this PC are: at first, then every `temperature_every_s`. A camera, or a PC, that says nothing has no line.
  void mind_the_heat() {
    heat_said_ns = clock.now();
    for (const Eye eye : {Eye::left, Eye::right}) {
      const std::optional<CameraHeat> heat = hardware.heat ? hardware.heat(eye) : std::nullopt;
      if (!heat) continue;
      tell_event({{"event", "camera_temperature"}, {"eye", name_of(eye)}, {"sensor_c", or_null(heat->sensor_c)},
                  {"board_c", or_null(heat->board_c)}, {"powered_s", or_null(heat->powered_s)}}, heat_said_ns);
    }
    const PcHeat pc = hardware.pc ? hardware.pc() : pc_heat();
    if (!pc.cpu_c && !pc.mhz_least && !pc.mhz_most) return;
    tell_event({{"event", "pc_temperature"}, {"cpu_c", or_null(pc.cpu_c)}, {"cpu_mhz_least", or_null(pc.mhz_least)},
                {"cpu_mhz_most", or_null(pc.mhz_most)}}, heat_said_ns);
  }

  /// The eye box's counts, once a second; nothing from a box that has none.
  void mind_the_box() {
    box_said_ns = clock.now();
    if (!hardware.box) return;
    const std::optional<BoxCounts> counts = hardware.box->counts();
    if (!counts) return;
    tell_event({{"event", "eye_box"}, {"pulses", counts->pulses}, {"left_exposures", counts->exposures[0]},
                {"right_exposures", counts->exposures[1]}, {"mismatches", counts->mismatches}}, box_said_ns);
  }

  /// What the room that is left calls for, one step after the other, though they come due together.
  void mind_the_space() {
    const std::uint64_t looks = drives.looks();
    if (looks == seen_looks) return;
    seen_looks = looks;
    const Space room = space();
    const double hours = room.hours_left(keeper.condensed() ? Keep::condensed : Keep::full);
    const auto due = [&](SpaceState state) { return room.state >= state && given_up < state; };
    const auto say = [&](NoteWord::Kind kind, std::string_view name, const std::string& why) {
      NoteWord note;
      note.kind = kind, note.at_ns = clock.now(), note.value = hours;
      note.name.set(name), note.why.set(why), note.who.set("automatic");
      take(note);
    };
    const auto number = [](double value) {
      std::array<char, 32> text;
      std::snprintf(text.data(), text.size(), "%g", value);
      return std::string(text.data());
    };
    const SpaceLimits& l = space_limits;
    if (due(SpaceState::low)) {
      given_up = SpaceState::low;
      say(NoteWord::Kind::event, kSpaceLow, "room for less than " + number(l.warn_hours) + " h more of this");
    }
    if (due(SpaceState::condensed)) {
      given_up = SpaceState::condensed;
      say(NoteWord::Kind::condense, "condensed", "room for less than " + number(l.condense_minutes) + " minutes more of full video");
    }
    if (due(SpaceState::no_video)) {
      given_up = SpaceState::no_video;
      if (!no_video) say(NoteWord::Kind::stop_video, "video_stopped", "what room is left is for " + number(l.patches_hours) + " h of patches and measurements");
    }
    if (due(SpaceState::no_patches)) {
      given_up = SpaceState::no_patches;
      if (!no_patches) say(NoteWord::Kind::stop_patches, "patches_stopped", needs.one_drive ? "what room is left is for " + number(l.rows_hours) + " h of measurements" : "the drive is full");
    }
  }

  bool take_words() {
    std::size_t left_over = words.size();
    const bool any = left_over > 0;
    for (; left_over > 0; --left_over) {
      std::visit([this](const auto& word) { take(word); }, words.front());
      words.pop();
    }
    return any;
  }

  bool take_exchanges() {
    std::size_t left_over = met.size();
    const bool any = left_over > 0;
    for (; left_over > 0; --left_over) {
      exchange_bytes.resize(bytes_of_row<ExchangeRow>());
      pack_row(ExchangeRow{met.front()}, exchange_bytes);
      exchanges.put(exchange_bytes);
      met.pop();
    }
    return any;
  }

  /// The first image after a camera's silence can be told of long before the other eye's images of that silence:
  /// in step, as soon as it is read. It waits here until the rows get near, or something else is there too.
  struct Ahead {
    std::optional<CameWord> came;
    std::optional<MeasuredWord> measured;
  };
  void take(const CameWord& w) {
    if (ahead[index(w.eye)].came || rows.starts_over(w.counting)) let_in();
    if (rows.far_ahead(w.counting, w.header.pulse)) {
      if (!ahead[1 - index(w.eye)].came) {
        ahead[index(w.eye)].came = w;
        return;
      }
      let_in();
    }
    place(w);
    let_in_if_near();
  }
  void take(const MeasuredWord& w) {
    Ahead& mine = ahead[index(w.eye)];
    // Its image may have come while it still belonged to no run; then this is the first that is heard of it.
    if (!mine.came && rows.far_ahead(w.counting, w.header.pulse)) take(CameWord{w.eye, w.header, Recorder::kNoPlace, w.counting});
    if (w.counting.run != 0 && mine.came && mine.came->counting.start == w.counting.start && mine.came->header.pulse == w.header.pulse) mine.measured = w;
    else place(w);
  }
  void take(const SampleWord& w) {
    if (rows.starts_over(w.counting) || rows.far_ahead(w.counting, w.sample.pulse)) let_in();
    if (!rows.sample(w)) ++without_row;
    let_in_if_near();
  }
  void let_in_if_near() {
    for (const Ahead& one : ahead) {
      if (one.came && !rows.far_ahead(one.came->counting, one.came->header.pulse)) return let_in();
    }
  }
  void let_in() {
    const bool right_first = ahead[0].came && ahead[1].came && ahead[1].came->header.pulse < ahead[0].came->header.pulse;
    for (const std::size_t k : {right_first ? 1 : 0, right_first ? 0 : 1}) {
      Ahead one = std::move(ahead[k]);
      ahead[k] = {};
      if (one.came) place(*one.came);
      if (one.measured) place(*one.measured);
    }
  }

  void place(const CameWord& w) {
    std::int64_t at = 0;
    if (rows.came(w.eye, w.header, w.counting, at)) {
      next_image[index(w.eye)] = w.header.pulse + 1;
      keeper.image(w.eye, w.place, at, rows.restarts(), true);
      return;
    }
    stray(w.eye, w.header);
    keeper.stray(w.eye, w.place);
  }
  void place(const MeasuredWord& w) {
    const bool has_row = rows.measured(w);
    Strays& s = strays[index(w.eye)];
    const auto its = std::find(s.unmeasured.begin(), s.unmeasured.end(), w.header.frame);
    const bool was_told = its != s.unmeasured.end();
    if (was_told) s.unmeasured.erase(s.unmeasured.begin(), its + 1);
    if (has_row && was_told && s.count > 0) --s.count;  // believed again in between: it got its row after all
    if (!has_row && !was_told) ++without_row;           // there is a row, or was, and it says that nobody looked
  }

  /// An image with no row. One event a second says how many, and which.
  void stray(Eye eye, const ImageHeader& header) {
    Strays& s = strays[index(eye)];
    if (s.count++ == 0) s.first = header.pulse;
    s.last = header.pulse;
    s.unmeasured.push_back(header.frame);
    if (s.unmeasured.size() > kLatest) s.unmeasured.pop_front();
  }

  bool take_notes() {
    bool any = let_notes_go(false);
    NoteWord note;
    while (notes.take(note)) {
      any = true;
      if (note.start && rows.ahead_of(*note.start) && held_notes < held_back.size()) {
        held_back[held_notes++] = note;  // a camera's thread tells of a count before its rows come: it waits for them, here
        continue;
      }
      take(note);
    }
    return let_notes_go(false) || any;
  }
  /// The notes held for a count the rows have now come to, or held `kHeldNs` (a count the rows never come to: the pairing thread
  /// numbered it otherwise, review New-3), or all of them. One let go for its age has the rows' run of that moment.
  static constexpr std::int64_t kHeldNs = 2'000'000'000;
  bool let_notes_go(bool all) {
    std::size_t kept = 0;
    const std::size_t had = held_notes;
    const std::int64_t now = clock.now();
    for (std::size_t k = 0; k < had; ++k) {
      if (all || !rows.ahead_of(*held_back[k].start) || now - held_back[k].at_ns > kHeldNs) take(held_back[k]);
      else held_back[kept++] = held_back[k];
    }
    held_notes = kept;
    return kept != had;
  }

  void take(const NoteWord& note) {
    if (note.kind == NoteWord::Kind::setting) {
      const auto json = [](std::string_view text) {
        Json out = Json::parse(text, nullptr, false);
        return out.is_discarded() ? Json(text) : out;
      };
      Json line = stamp(note.at_ns, note.pulse);
      line["setting"] = note.name.text();
      if (note.eye != Eye::not_stated) line["eye"] = name_of(note.eye);
      line["was"] = json(note.why.text());
      line["is"] = json(note.is.text());
      line["who"] = note.who.text();
      if (note.number) line["number"] = *note.number;
      put(settings, line);
      return;
    }
    Json line = stamp(note.at_ns, note.pulse);
    if (note.start) line["run"] = rows.run_of(*note.start).value_or(rows.run());
    line["event"] = note.name.text();
    if (note.eye != Eye::not_stated) line["eye"] = name_of(note.eye);
    if (note.who.size > 0) line["who"] = note.who.text();
    if (note.why.size > 0) line["why"] = note.why.text();
    if (!std::isnan(note.value)) line["value"] = note.value;
    if (note.count) line["count"] = *note.count;
    if (note.kind == NoteWord::Kind::condense) {
      if (keeper.condensed()) return;
      keeper.condense();
      condensed_ns = note.at_ns;
    } else if (note.kind == NoteWord::Kind::stop_video) {
      keeper.stop();
      no_video = true;
      line["left_from"] = next_image[0], line["right_from"] = next_image[1];  // the first pulses without
    } else if (note.kind == NoteWord::Kind::stop_patches) {
      line["from_row"] = live_bin_rows + rows.measured_and_open();  // the first row without
      rows.no_patches();
      no_patches = true;
      patches_until = line["from_row"].get<std::uint64_t>();
      mind_the_patches_end();
    }
    if (note.kind != NoteWord::Kind::event || note.name.text() == kSpaceLow) {
      const std::lock_guard hold(given_up_mutex);
      given_up_lines.push_back(line.dump(-1, ' ', false, Json::error_handler_t::replace));
    }
    put(events, line);
  }

  Json stamp(std::int64_t at_ns, std::optional<std::uint64_t> pulse) const {
    return {{"lab_ns", lab(at_ns).ns}, {"run", rows.run()}, {"pulse", pulse.value_or(rows.newest())}};
  }
  void tell_event(const Json& event) { tell_event(event, clock.now()); }
  void tell_event(const Json& event, std::int64_t at_ns) {
    Json line = stamp(at_ns, std::nullopt);
    line.update(event);
    put(events, line);
  }
  void put(Log& log, const Json& line) {
    // A name with bytes that are no text would otherwise throw here.
    log.put(line.dump(-1, ' ', false, Json::error_handler_t::replace) + "\n");
  }

  // What the rows tell.
  void write(Open& open) override {
    write_row(open);
    mind_the_patches_end();
  }
  /// Once the rows measured before patches stopped are written, so are their patches: nothing more goes to patches.bin.
  void mind_the_patches_end() {
    if (!patches_until || live_bin_rows < *patches_until) return;
    patches.nothing_more();
    patches_until.reset();
  }
  void write_row(Open& open) {
    Row& row = open.row;
    if (hardware.box) {
      const BoxPulse box = hardware.box->at(row.pulse);
      row.box_pulse = box.pulse, row.box_apart_100ns = box.apart_100ns;
    }
    row.lab.error_ns = lab_error(row);
    row_bytes.resize(bytes_of_row<Row>());
    pack_row(open.row, row_bytes);
    if (!live_bin.put(row_bytes)) return;
    const std::uint64_t at = live_bin_rows++;
    const auto there = [](const Patches& p) { return p.p1.at[0] >= 0 || p.p4.at[0] >= 0; };
    if (!there(open.patches[0]) && !there(open.patches[1])) return;
    if (deep_patches) {
      patch_bytes.resize(bytes_of_row<DeepPatchRow>());
      pack_row(DeepPatchRow{at, open.row.pulse, open.row.run, open.patches}, patch_bytes);
    } else {
      patch_bytes.resize(bytes_of_row<PatchRow>());
      pack_row(PatchRow{at, open.row.pulse, open.row.run, open.patches}, patch_bytes);
    }
    patches.put(patch_bytes);
  }
  /// How far `lab_ns` may be off: the kernel's largest error of the calendar clock as last looked at, while it is synchronized, and
  /// the error of the moment on this PC's clock. Unknown otherwise.
  std::uint32_t lab_error(const Row& row) const noexcept {
    if (row.lab.ns == 0 || !lab_most_ns || *lab_most_ns < 0) return live::kErrorUnknown;
    const bool at_arrival = row.sent == Sent::none || (row.flags & live::kArrivalTime) != 0;  // an arrival is this PC's own moment
    if (!at_arrival && row.mid_pc_error_ns == live::kErrorUnknown) return live::kErrorUnknown;
    const std::int64_t error = *lab_most_ns + (at_arrival ? 0 : row.mid_pc_error_ns);
    return error >= live::kErrorUnknown ? live::kErrorUnknown : static_cast<std::uint32_t>(error);
  }
  void lost(std::int64_t at) override { keeper.lost(at); }
  void upto(std::int64_t at, std::uint64_t pulse, std::optional<std::int64_t> lab_ns) override {
    if (!keeper.upto(at, lab_ns)) return;
    // Which images were kept by this rule, and not for a loss: a reader tells them apart by this.
    tell_event({{"event", "audit"}, {"run", rows.run()}, {"restarts", rows.restarts()}, {"pulse", pulse}, {"pulses", keeper.audit_places()},
                {"lab_ns", *lab_ns}});
  }
  void new_run(std::uint32_t run, std::uint64_t pulse, const char* why) override {
    tell_event({{"event", "run"}, {"run", run}, {"pulse", pulse}, {"why", why}});
  }
  void absent(std::uint32_t run, std::uint64_t first, std::uint64_t last) override {
    tell_event({{"event", "absent"}, {"run", run}, {"first", first}, {"last", last}});
  }

  /// What cannot be written, and what can be again. At every pass, or a short trouble would go untold.
  void tell_errors() {
    const auto file = [this](int& was, int is, const auto& name) {
      if (is == was) return;
      was = is;
      if (is != 0) tell_event({{"event", "cannot_write"}, {"file", name}, {"why", reason(is)}});
      else tell_event({{"event", "writing_again"}, {"file", name}});
    };
    const std::array<const Log*, 5> logs{&live_bin, &events, &settings, &exchanges, &patches};
    for (std::size_t k = 0; k < logs.size(); ++k) file(said_error[k], logs[k]->error(), logs[k]->name());
    file(said_error[5], left.error(), "video of the left eye");
    file(said_error[6], right.error(), "video of the right eye");
  }

  /// What was lost since it was last told.
  void tell_losses() {
    const auto count = [this](std::size_t k, std::uint64_t is, const char* event, const char* eye = nullptr) {
      if (is <= said_count[k]) return;
      Json line{{"event", event}, {"count", is - said_count[k]}};
      if (eye) line["eye"] = eye;
      said_count[k] = is;
      tell_event(line);
    };
    count(0, live_bin.lost(), "rows_lost");
    count(1, patches.lost(), "patches_lost");
    count(2, left.counts().lost, "video_lost", "left");
    count(3, right.counts().lost, "video_lost", "right");
    count(4, notes_refused + events.lost() + settings.lost(), "notes_lost");
    count(5, unheard + without_row, "not_noted");
    count(6, unmet + exchanges.lost(), "exchanges_lost");
    for (const Eye eye : {Eye::left, Eye::right}) {
      Strays& s = strays[index(eye)];
      if (s.count > 0) tell_event({{"event", "no_row"}, {"eye", name_of(eye)}, {"count", s.count}, {"first", s.first}, {"last", s.last}});
      s.count = 0;
    }
  }

  /// Everything to its file, and each file closed: the storage's first, so that what it lost is still told of.
  void finish() {
    let_in();
    let_notes_go(true);
    rows.finish();
    keeper.end(rows.end());
    storage_files->finish();
    left.join();
    right.join();
    const Recorder::EyeCounts l = left.counts(), r = right.counts();
    stored["closed"] = {{"lab_ns", lab(clock.now()).ns},
                        {"patches.bin", patches.sum()},
                        {"patches", patches.items()},
                        {"patches_lost", patches.lost()},
                        {"images", {{"left", l.images}, {"right", r.images}}},
                        {"images_lost", {{"left", l.lost}, {"right", r.lost}}}};
    const bool kept = patches.whole() && left.whole() && right.whole() && write_json(folder.storage / "storage.json", stored) == 0;
    tell_errors();
    tell_losses();
    tell_event({{"event", "closed"}});
    session_files->finish();
    about["closed"] = {{"lab_ns", lab(clock.now()).ns},
                       {"live.bin", live_bin.sum()},
                       {"events.jsonl", events.sum()},
                       {"settings.jsonl", settings.sum()},
                       {"exchanges.bin", exchanges.sum()},
                       {"rows", live_bin.items()},
                       {"rows_lost", live_bin.lost()},
                       {"video_kept", keeper.condensed() ? "condensed" : "full"}};
    // Not said of a file that is not all there: what was cut is for `check` to name.
    const bool rows_whole = live_bin.whole() && events.whole() && settings.whole() && exchanges.whole();
    in_order = rows_whole && write_json(folder.session / "live.json", about) == 0 && kept;
    held.reset(), root_held.reset();  // nothing more is written: it may be copied
  }

  struct Strays {
    std::uint64_t count = 0, first = 0, last = 0;
    std::deque<std::uint64_t> unmeasured;  // by frame number, for a new run repeats a pulse. Told of as they came; what was found in them is not told again
  };

  const RecordLimits limits;
  const Hardware hardware;
  Clock& clock;
  const LabClock lab;
  const double rate_hz;
  Folders folder;
  Descriptor root_held, held;  // before anything is written
  const std::string id;
  Json about, stored;

  Queue<Word, kWords> words;
  Queue<TimeExchange, kExchanges> met;
  Notes notes;
  std::array<NoteWord, 16> held_back{};  // notes of a count ahead of the rows (`take_notes`)
  std::size_t held_notes = 0;
  const bool deep_patches;  // u16 in patches.bin, for a camera of more than 8 bits
  Log live_bin, events, settings, exchanges, patches;
  Video left, right;
  Rows rows;
  Keeper keeper;

  static constexpr std::int64_t kNotYet = std::numeric_limits<std::int64_t>::min();
  const SpaceLimits space_limits;
  const Space::Needs needs;
  const std::int64_t lab_clock_every_ns;
  const std::int64_t temperature_every_ns;
  std::int64_t heat_said_ns = 0, box_said_ns = 0;
  std::optional<std::int64_t> lab_most_ns;
  std::int64_t lab_clock_looked_ns = 0;
  std::optional<std::int64_t> lab_clock_said_ns;
  LabClockState::Is lab_clock_was = LabClockState::Is::unknown;
  std::atomic<std::int64_t> condensed_ns;
  std::atomic<SpaceState> given_up{SpaceState::enough};
  Drives drives;
  std::uint64_t seen_looks = 0;
  std::atomic<bool> no_video{false}, no_patches{false};

  mutable std::mutex given_up_mutex;  // between the recorder's own thread and whoever asks: not the path's
  std::vector<std::string> given_up_lines;

  std::vector<std::byte> row_bytes, patch_bytes, exchange_bytes;
  std::uint64_t live_bin_rows = 0;
  std::optional<std::uint64_t> patches_until;  // once patches have stopped: the first row without
  std::array<std::uint64_t, 2> next_image{};  // after the last pulse of which an image came
  std::array<Ahead, 2> ahead{};
  std::array<Strays, 2> strays{};
  std::array<int, 7> said_error{};
  std::array<std::uint64_t, 7> said_count{};
  std::int64_t told_ns = 0;

  std::atomic<std::uint64_t> notes_refused{0}, unmet{0}, unheard{0}, without_row{0};
  std::atomic<bool> closing{false}, ended{false}, in_order{false};
  Wake for_owner;
  std::optional<LogWriter> session_files, storage_files;
  std::thread thread;
};

Recorder::Recorder(const Places& places, const Setup& setup, Keep keep, RecordLimits limits, Clock& clock, LabClock lab, Hardware hardware)
    : work_(std::make_unique<Work>(places, setup, keep, std::move(limits), clock, std::move(lab), std::move(hardware))) {}

Recorder::~Recorder() = default;

std::uint64_t Recorder::image(Eye eye, const ImageHeader& header, std::span<const std::uint8_t> pixels) noexcept {
  Work& w = *work_;
  if (w.closing.load(std::memory_order_relaxed)) return kNoPlace;
  return (eye == Eye::right ? w.right : w.left).put(header, pixels);
}

void Recorder::came(Eye eye, const ImageHeader& header, std::uint64_t place, Counting counting) noexcept {
  if (!work_->words.put(CameWord{eye, header, place, counting})) not_noted();
}

void Recorder::measured(Eye eye, const ImageHeader& header, Counting counting, const Found& found,
                        const live::EyeSample& judged, const Patches& patches) noexcept {
  if (!work_->words.put(MeasuredWord{eye, header, counting, found, judged, patches})) not_noted();
}

void Recorder::sample(const live::Sample& sample, Counting counting, std::uint32_t settings, const SampleTimes& times,
                      Sent sent) noexcept {
  if (!work_->words.put(SampleWord{sample, counting, settings, times, sent})) not_noted();
}

void Recorder::exchange(const TimeExchange& exchange) noexcept {
  if (work_->closing.load(std::memory_order_relaxed) || !work_->met.put(exchange)) ++work_->unmet;
}

void Recorder::not_noted() noexcept { ++work_->unheard; }

bool Recorder::event(const Note& given) noexcept {
  NoteWord note;
  note.value = given.value, note.eye = given.eye, note.pulse = given.pulse, note.count = given.count, note.at_ns = given.at_ns;
  note.start = given.start;
  return work_->hand_over(note, note.name.set(given.event) && note.why.set(given.why) && note.who.set(given.who));
}

bool Recorder::setting(std::string_view name, Eye eye, std::string_view was, std::string_view is, std::string_view who,
                       std::optional<std::uint64_t> pulse, std::optional<std::uint32_t> number) noexcept {
  NoteWord note;
  note.kind = NoteWord::Kind::setting, note.eye = eye, note.pulse = pulse, note.number = number;
  return work_->hand_over(note, note.name.set(name) && note.why.set(was) && note.is.set(is) && note.who.set(who));
}

bool Recorder::condense(std::string_view who) noexcept {
  NoteWord note;
  note.kind = NoteWord::Kind::condense;
  return work_->hand_over(note, note.name.set("condensed") && note.who.set(who));
}

bool Recorder::keep_all(std::string_view who) noexcept {
  NoteWord note;
  work_->hand_over(note, note.name.set("refused") && note.who.set(who) &&
                             note.why.set("condensed video does not become full again: what was let go is gone"));
  return false;
}

bool Recorder::stop_video(std::string_view why) noexcept {
  NoteWord note;
  note.kind = NoteWord::Kind::stop_video;
  return work_->hand_over(note, note.name.set("video_stopped") && note.why.set(why));
}

bool Recorder::stop_patches(std::string_view why) noexcept {
  NoteWord note;
  note.kind = NoteWord::Kind::stop_patches;
  return work_->hand_over(note, note.name.set("patches_stopped") && note.why.set(why));
}

void Recorder::close() noexcept { work_->closing.store(true, std::memory_order_release); }

bool Recorder::wait(std::chrono::nanoseconds longest) noexcept {
  if (!work_->ended.load(std::memory_order_acquire)) work_->for_owner.wait(longest.count());
  return work_->ended.load(std::memory_order_acquire);
}

bool Recorder::closed() const noexcept { return work_->ended.load(std::memory_order_acquire) && work_->in_order; }

std::uint32_t Recorder::number() const noexcept { return work_->folder.number; }

Recorder::Counts Recorder::counts() const noexcept {
  const Work& w = *work_;
  return {.rows = w.live_bin.items(),
          .rows_lost = w.live_bin.lost(),
          .patches = w.patches.items(),
          .patches_lost = w.patches.lost(),
          .exchanges = w.exchanges.items(),
          .exchanges_lost = w.unmet + w.exchanges.lost(),
          .eyes = {w.left.counts(), w.right.counts()},
          .notes_lost = w.notes_refused + w.events.lost() + w.settings.lost(),
          .not_noted = w.unheard + w.without_row};
}

Space Recorder::space() const noexcept { return work_->space(); }

Recorder::Kept Recorder::kept() const noexcept {
  return {.video = !work_->no_video, .condensed = work_->condensed_ns != Work::kNotYet, .patches = !work_->no_patches};
}

std::vector<std::string> Recorder::given_up() const {
  const std::lock_guard hold(work_->given_up_mutex);
  return work_->given_up_lines;
}

std::string Recorder::trouble() const {
  const Work& w = *work_;
  std::string out;
  const auto add = [&out](const std::string& name, int error) {
    if (error != 0) out += (out.empty() ? "" : "; ") + name + ": " + reason(error);
  };
  for (const Log* log : {&w.live_bin, &w.events, &w.settings, &w.exchanges, &w.patches}) add(log->name(), log->error());
  add("video of the left eye", w.left.error());
  add("video of the right eye", w.right.error());
  return out;
}

bool Recorder::behind() const noexcept {
  const Work& w = *work_;
  return w.words.size() > kWords / 2 || w.left.crowded() || w.right.crowded() || w.live_bin.crowded() || w.patches.crowded();
}

}  // namespace xeyes
