#include "record_files.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace xeyes {
namespace {

using namespace std::chrono_literals;

constexpr std::size_t kAtOnce = 1 << 20;        // bytes in one write of a log
constexpr std::int64_t kSyncNs = 1'000'000'000;  // a power cut costs about this much of the rows
constexpr auto kNap = 2ms;

constexpr auto kCrcTables = [] {
  std::array<std::array<std::uint32_t, 256>, 8> t{};
  for (std::uint32_t n = 0; n < 256; ++n) {
    std::uint32_t c = n;
    for (int bit = 0; bit < 8; ++bit) c = (c & 1) ? 0xEDB88320U ^ (c >> 1) : c >> 1;
    t[0][n] = c;
  }
  for (std::size_t n = 0; n < 256; ++n) {
    for (std::size_t k = 1; k < 8; ++k) t[k][n] = t[0][t[k - 1][n] & 0xFF] ^ (t[k - 1][n] >> 8);
  }
  return t;
}();

std::uint32_t word(const std::byte* at) noexcept {
  std::uint32_t out = 0;
  for (std::size_t k = 0; k < 4; ++k) out |= std::to_integer<std::uint32_t>(at[k]) << (8 * k);
  return out;
}

/// Rounded down, below 0 too.
std::int64_t part(std::int64_t at, std::int64_t length) noexcept {
  return at >= 0 ? at / length : -((length - 1 - at) / length);
}

Json moment(const ImageHeader& header, const std::function<LabTime(std::int64_t)>& lab) {
  const LabTime at = header.arrived_ns != 0 ? lab(header.arrived_ns) : LabTime{};
  return {{"frame", header.frame}, {"pulse", header.pulse}, {"camera_ns", header.camera_ns},
          {"arrived_ns", header.arrived_ns}, {"lab_ns", at.ns}, {"lab_error_ns", at.error_ns}};
}

}  // namespace

void Crc32::add(std::span<const std::byte> bytes) noexcept {
  const auto& t = kCrcTables;
  std::uint32_t c = state_;
  const std::byte* at = bytes.data();
  std::size_t left = bytes.size();
  for (; left >= 8; left -= 8, at += 8) {
    const std::uint32_t a = c ^ word(at), b = word(at + 4);
    c = t[7][a & 0xFF] ^ t[6][a >> 8 & 0xFF] ^ t[5][a >> 16 & 0xFF] ^ t[4][a >> 24] ^ t[3][b & 0xFF] ^ t[2][b >> 8 & 0xFF] ^
        t[1][b >> 16 & 0xFF] ^ t[0][b >> 24];
  }
  for (; left > 0; --left, ++at) c = t[0][(c ^ std::to_integer<std::uint32_t>(*at)) & 0xFF] ^ (c >> 8);
  state_ = c;
}

std::string crc_text(std::uint32_t crc) {
  std::array<char, 11> text;
  std::snprintf(text.data(), text.size(), "0x%08x", static_cast<unsigned>(crc));
  return text.data();
}

std::string reason(int error) { return error == kGone ? "the file was removed" : std::strerror(error); }

std::pair<std::size_t, int> write_to(int fd, std::span<const std::byte> bytes) noexcept {
  std::size_t done = 0;
  while (done < bytes.size()) {
    const ssize_t wrote = ::write(fd, bytes.data() + done, bytes.size() - done);
    if (wrote > 0) {
      done += static_cast<std::size_t>(wrote);
    } else if (wrote == 0 || errno != EINTR) {
      return {done, wrote == 0 ? ENOSPC : errno};
    }
  }
  return {done, 0};
}

bool gone(int fd) noexcept {
  struct stat is;
  return fstat(fd, &is) == 0 && is.st_nlink == 0;
}

int write_json(const std::filesystem::path& path, const Json& json) {
  const std::string text = json.dump(1) + "\n";
  std::filesystem::path first = path;
  first += ".part";
  const Descriptor file(::open(first.c_str(), O_CREAT | O_TRUNC | O_WRONLY | O_CLOEXEC, 0644));
  if (!file) return errno;
  if (const int error = write_to(file.get(), std::as_bytes(std::span(text))).second) return error;
  if (::fsync(file.get()) != 0) return errno;
  return std::rename(first.c_str(), path.c_str()) == 0 ? 0 : errno;
}

// A log ---------------------------------------------------------------------------------------------

Log::Log(const std::filesystem::path& folder, std::string name, std::size_t item, std::size_t room, double retry_s)
    : name_(std::move(name)),
      path_(folder / name_),
      item_(item),
      ring_(room),
      file_(::open(path_.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0644)),
      patience_(retry_s) {
  if (!file_) throw RecordError(name_ + ": " + std::strerror(errno));
}

Log::~Log() {
  std::error_code ignored;
  if (!kept_) std::filesystem::remove(path_, ignored);
}

bool Log::put(std::span<const std::byte> bytes) noexcept {
  const std::uint64_t at = put_.load(std::memory_order_relaxed);
  if (bytes.size() > ring_.size() - (at - taken_.load(std::memory_order_acquire))) {
    ++refused_;
    return false;
  }
  const std::size_t from = at % ring_.size(), first = std::min(bytes.size(), ring_.size() - from);
  std::copy_n(bytes.begin(), first, ring_.begin() + static_cast<std::ptrdiff_t>(from));
  std::copy(bytes.begin() + static_cast<std::ptrdiff_t>(first), bytes.end(), ring_.begin());
  ++given_;
  put_.store(at + bytes.size(), std::memory_order_release);
  return true;
}

std::size_t Log::write_some() noexcept {
  const std::uint64_t at = taken_.load(std::memory_order_relaxed);
  const std::size_t waiting = put_.load(std::memory_order_acquire) - at;
  const std::size_t from = at % ring_.size();
  const std::size_t size = std::min({waiting, ring_.size() - from, kAtOnce});
  if (size == 0) return 0;
  const auto bytes = std::span<const std::byte>(ring_).subspan(from, size);
  auto [wrote, error] = gone_ ? std::pair{size, kGone} : writes_(file_.get(), bytes);
  if (error == ENOSPC && reopen()) {  // once for each refusal; refused again, it waits its turn as before
    const auto [more, again] = writes_(file_.get(), bytes.subspan(wrote));
    wrote += more, error = again;
  }
  if (!gone_) {
    crc_.add(bytes.first(wrote));
    const std::uint64_t before = bytes_;
    bytes_ += wrote;
    done_ += item_ != 0 ? bytes_ / item_ - before / item_
                        : static_cast<std::uint64_t>(std::count(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(wrote), std::byte{'\n'}));
    unsynced_ |= wrote > 0;
  }
  error_ = error;
  if (error > 0) patience_.begin();
  taken_.store(at + wrote, std::memory_order_release);
  return wrote;
}

bool Log::pump() noexcept {
  if (!file_) return false;  // closed, for nothing more comes
  const std::int64_t now = real_clock().now();
  if (now - synced_ns_ >= kSyncNs && !gone_) {
    synced_ns_ = now;
    if (gone(file_.get())) gone_ = true, error_ = kGone;
    if (unsynced_) ::fsync(file_.get());
    unsynced_ = false;
  }
  if (patience_.over() && write_some() > 0) return true;
  if (nothing_more_.load(std::memory_order_acquire) && taken_.load(std::memory_order_relaxed) == put_.load(std::memory_order_acquire)) {
    close_file();
  }
  return false;
}

/// A drive may keep room for a file that is open and give it to no other, the file itself included: on ext4 the rows were refused
/// with up to 512,000 bytes free, and once the program had ended live.bin took all of it at once (P57). Each refused write had
/// set the last free stretch aside as live.bin's own preallocation and dropped it again. ext4's documentation: "Each large file
/// will have its blocks allocated out of its own unique preallocation pool" (`mb_stream_req`,
/// docs.kernel.org/admin-guide/ext4.html), and "When the file is closed, the unused speculative allocations are of course
/// freed" (docs.kernel.org/filesystems/ext4/allocators.html), both as of 2026-12-19. So a refused file is closed, opened again
/// by its name to add to its end, and written once more. Not if it was removed; if it cannot be opened again, it is as good as.
bool Log::reopen() noexcept {
  if (gone(file_.get())) return false;
  ::fsync(file_.get());  // as at every close; on a full drive it may fail, and the close goes on all the same
  file_.reset();
  file_.reset(::open(path_.c_str(), O_WRONLY | O_APPEND | O_CLOEXEC));
  if (file_) return true;
  gone_ = true, error_ = kGone;
  return false;
}

void Log::close_file() noexcept {
  if (!gone_ && gone(file_.get())) gone_ = true, error_ = kGone;
  if (!gone_ && ::fsync(file_.get()) != 0 && error_ == 0 && errno != EINVAL) error_ = errno;
  file_.reset();
}

void Log::finish() noexcept {
  const std::int64_t until = real_clock().now() + 3 * patience_.retry_ns();
  while (file_ && put_.load(std::memory_order_acquire) != taken_ && real_clock().now() < until) {
    if (!patience_.over() || write_some() == 0) std::this_thread::sleep_for(kNap);
  }
  if (file_) close_file();
  finished_ = true;
}

std::uint64_t Log::lost() const noexcept {
  if (gone_) return refused_ + given_;
  return refused_ + (finished_ ? given_ - done_ : 0);
}

Json Log::sum() const { return {{"bytes", bytes_}, {"crc32", crc_text(crc_.value())}}; }

LogWriter::LogWriter(std::vector<Log*> logs, const std::function<void()>& at_start)
    : thread_([this, logs = std::move(logs), at_start] {
        if (at_start) at_start();
        for (;;) {
          const bool last = ending_.load(std::memory_order_acquire);  // before looking, so nothing is left
          bool wrote = false;
          for (Log* log : logs) wrote |= log->pump();
          if (last) break;
          if (!wrote) std::this_thread::sleep_for(kNap);
        }
        for (Log* log : logs) log->finish();
      }) {}

void LogWriter::finish() noexcept {
  ending_.store(true, std::memory_order_release);
  if (thread_.joinable()) thread_.join();
}

// One eye's video -----------------------------------------------------------------------------------

Video::Video(Plan plan)
    : plan_(std::move(plan)),
      record_bytes_(kImageHeaderBytes + plan_.pixels),  // `pixels` as the camera's format has them
      memory_(record_bytes_ * plan_.places),  // written now, so the first images find it there
      slots_(plan_.places),
      patience_(plan_.retry_s) {
  for (std::size_t k = 0; k < slots_.size(); ++k) slots_[k].record = memory_.data() + k * record_bytes_;
  thread_ = std::thread([this] { run(); });
}

Video::~Video() {
  if (!thread_.joinable()) return;
  end({}, 0);  // nothing is let go on the way out
  join();
}

void Video::join() noexcept {
  if (thread_.joinable()) thread_.join();
}

std::uint64_t Video::put(const ImageHeader& header, std::span<const std::uint8_t> pixels) noexcept {
  const std::uint64_t place = put_.load(std::memory_order_relaxed);
  if (place - freed_.load(std::memory_order_acquire) == slots_.size() || pixels.size() != plan_.pixels) {
    ++lost_;
    return Recorder::kNoPlace;
  }
  Slot& slot = slots_[place % slots_.size()];
  slot.header = header;
  if (pack(header, {slot.record, kImageHeaderBytes}) == 0) {
    ++lost_;
    return Recorder::kNoPlace;
  }
  std::memcpy(slot.record + kImageHeaderBytes, pixels.data(), pixels.size());
  put_.store(place + 1, std::memory_order_release);
  return place;
}

void Video::decide(std::uint64_t place, const Fate& fate) noexcept {
  for (; told_ <= place; ++told_) {
    Slot& slot = slots_[told_ % slots_.size()];
    slot.fate = fate;
    if (!fate.write) dropped_.fetch_add(1, std::memory_order_relaxed);
    slot.decided.store(told_ + 1, std::memory_order_release);
  }
}

void Video::end(const Fate& rest, std::int64_t end) noexcept {
  const std::uint64_t all = put_.load(std::memory_order_acquire);
  if (all > 0) decide(all - 1, rest);
  end_at_ = end;
  ending_.store(true, std::memory_order_release);
}

void Video::run() noexcept {
  if (plan_.at_thread_start) plan_.at_thread_start();
  for (;;) {
    const bool last = ending_.load(std::memory_order_acquire);
    const std::uint64_t place = freed_.load(std::memory_order_relaxed);
    const bool there = place < put_.load(std::memory_order_acquire);
    Slot& slot = slots_[place % slots_.size()];
    if (there && slot.decided.load(std::memory_order_acquire) == place + 1) {
      if (slot.fate.write) {
        write(slot);
        if (slot.fate.every) write_every(slot);
        // Whatever this image's fate, and whether the drive took it or not: the session has come this far, so what was kept
        // for now and lies wholly before the last part up to here is never in the session's last part. Not only at the next
        // image kept for now, which may come long after or never: until then it held room that the rows need (XY-070).
        if (for_now_files_ > 0) let_go(slot.fate.at + 1 - plan_.last_part);
      } else {
        // Nothing more is to come: the video has stopped, and never starts again. Closed now, not at the end: a drive may hold room
        // for a file that is open, and the rows need it (P57).
        if (open_) finish_file();
        if (every_open_) finish_every();
        dropped_freed_.fetch_add(1, std::memory_order_relaxed);
      }
      freed_.store(place + 1, std::memory_order_release);
      continue;
    }
    if (last) break;
    std::this_thread::sleep_for(kNap);
  }
  // The last of them, as the recording ends: on the drive before their descriptions, which are synced, say what they hold.
  if (open_) finish_file(true);
  if (every_open_) finish_every(true);
  keep_the_end(end_at_ - plan_.last_part);
  if (const Descriptor folder(::open(plan_.folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)); folder) ::fsync(folder.get());
  for (const std::vector<File>* all : {&files_, &everies_}) {
    for (const File& file : *all) {  // a folder that vanished took its finished files along
      std::error_code error;
      if (std::filesystem::exists(path(file, ".ximg"), error)) continue;
      images_ -= file.images, lost_ += file.images;
      error_ = kGone;
    }
  }
}

std::filesystem::path Video::path(const File& file, const char* ending) const {
  std::array<char, 48> name;
  std::snprintf(name.data(), name.size(), "%s-%s%04llu%s", plan_.eye == Eye::left ? "left" : "right", file.every ? "every-" : "",
                static_cast<unsigned long long>(file.number), ending);
  return plan_.folder / name.data();
}

void Video::failed(int error) noexcept {
  error_ = error;
  patience_.begin();
}

bool Video::open_for(const Fate& fate) noexcept {
  const std::int64_t length = fate.for_now ? plan_.for_now : plan_.minute;
  if (open_ && (now_.restarts != fate.restarts || now_.for_now != fate.for_now ||
                part(fate.at, length) != part(now_.first_at, length))) {
    finish_file();
  }
  if (open_) return true;
  now_ = {};
  now_.number = numbers_ + 1;
  now_.for_now = fate.for_now;
  now_.restarts = fate.restarts;
  now_.first_at = fate.at;
  file_.reset(::open(path(now_, ".ximg").c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0644));
  if (!file_) {
    failed(errno);
    return false;
  }
  ++numbers_;
  return open_ = true;
}

void Video::write(const Slot& slot) noexcept {
  if (!patience_.over() || !open_for(slot.fate)) {
    ++lost_;
    return;
  }
  const std::span<const std::byte> record(slot.record, record_bytes_);
  const bool refused = plan_.refuse && plan_.refuse(plan_.eye, slot.header.pulse);
  const auto [wrote, error] = refused ? std::pair<std::size_t, int>{0, ENOSPC} : write_to(file_.get(), record);
  if (error != 0) {
    // Back to the last whole image, so that the next one can be read.
    const auto whole = static_cast<off_t>(now_.images * record_bytes_);
    const bool mended = wrote == 0 || (::ftruncate(file_.get(), whole) == 0 && ::lseek(file_.get(), whole, SEEK_SET) == whole);
    ++lost_;
    failed(error);
    if (!mended) finish_file();
    return;
  }
  error_ = 0;
  now_.crc.add(record);
  if (now_.images++ == 0) now_.first = slot.header;
  now_.last = slot.header;
  if (slot.fate.placed && !now_.ahead) now_.ahead = slot.fate.at - static_cast<std::int64_t>(slot.header.pulse);
  now_.last_at = slot.fate.at;
  ++images_;
  const std::int64_t now = real_clock().now();
  if (now - looked_ns_ >= kSyncNs) {
    looked_ns_ = now;
    if (gone(file_.get())) finish_file();
  }
}

/// The same image again, in the files of those kept so often: a minute's each, never only for now. What the drive refuses is
/// counted lost, as any image is.
void Video::write_every(const Slot& slot) noexcept {
  const Fate& fate = slot.fate;
  if (every_open_ && (every_.restarts != fate.restarts || part(fate.at, plan_.minute) != part(every_.first_at, plan_.minute))) finish_every();
  if (!every_open_) {
    every_ = {};
    every_.every = true;
    every_.number = every_numbers_ + 1;
    every_.restarts = fate.restarts;
    every_.first_at = fate.at;
    every_file_.reset(::open(path(every_, ".ximg").c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0644));
    if (!every_file_) {
      ++lost_;
      failed(errno);
      return;
    }
    ++every_numbers_;
    every_open_ = true;
  }
  const std::span<const std::byte> record(slot.record, record_bytes_);
  const auto [wrote, error] = write_to(every_file_.get(), record);
  if (error != 0) {
    const auto whole = static_cast<off_t>(every_.images * record_bytes_);
    const bool mended = wrote == 0 || (::ftruncate(every_file_.get(), whole) == 0 && ::lseek(every_file_.get(), whole, SEEK_SET) == whole);
    ++lost_;
    failed(error);
    if (!mended) finish_every();
    return;
  }
  every_.crc.add(record);
  if (every_.images++ == 0) every_.first = slot.header;
  every_.last = slot.header;
  if (!every_.ahead) every_.ahead = fate.at - static_cast<std::int64_t>(slot.header.pulse);
  every_.last_at = fate.at;
  ++images_;
}

void Video::finish_every(bool on_drive) noexcept {
  every_open_ = false;
  const bool lost = gone(every_file_.get());
  const int unsynced = !lost && on_drive && every_.images > 0 && ::fsync(every_file_.get()) != 0 ? errno : 0;
  every_file_.reset();
  if (lost) {
    images_ -= every_.images, lost_ += every_.images;
    failed(kGone);
    return;
  }
  if (every_.images == 0) {
    ::unlink(path(every_, ".ximg").c_str());
    return;
  }
  if (unsynced == 0) describe(every_);  // otherwise it is left without one, as a killed program's would be
  else failed(unsynced);
  everies_.push_back(every_);
}

void Video::finish_file(bool on_drive) noexcept {
  open_ = false;
  if (gone(file_.get())) {
    file_.reset();
    images_ -= now_.images, lost_ += now_.images;
    failed(kGone);
    return;
  }
  const int unsynced = on_drive && now_.images > 0 && ::fsync(file_.get()) != 0 ? errno : 0;
  file_.reset();
  if (now_.images == 0) {  // begun, and the disk took nothing
    ::unlink(path(now_, ".ximg").c_str());
    return;
  }
  if (unsynced == 0) describe(now_);  // otherwise it is left without one, as a killed program's would be
  else failed(unsynced);
  for_now_files_ += now_.for_now;
  files_.push_back(now_);
}

void Video::describe(File& file) noexcept {
  Json about = plan_.about;
  about["file"] = path(file, ".ximg").filename().string();
  about["eye"] = plan_.eye == Eye::left ? "left" : "right";
  about["number"] = file.number;
  about["restarts"] = file.restarts;
  about["kept"] = file.for_now ? "for now" : "yes";
  if (file.every) about["rule"] = "every";  // one image so often, whatever the eye did; the same images may lie in another file too
  about["images"] = file.images;
  about["image_bytes"] = record_bytes_;
  about["bytes"] = file.images * record_bytes_;
  about["crc32"] = crc_text(file.crc.value());
  about["first"] = moment(file.first, plan_.lab);
  about["last"] = moment(file.last, plan_.lab);
  const int error = write_json(path(file, ".json"), about);
  file.described = error == 0;
  if (error != 0) failed(error);
}

bool Video::whole() const noexcept {
  const auto described = [](const File& file) { return file.described; };
  return std::all_of(files_.begin(), files_.end(), described) && std::all_of(everies_.begin(), everies_.end(), described);
}

/// Removes what was kept only for now and lies wholly before that place in the session.
void Video::let_go(std::int64_t before) noexcept {
  std::erase_if(files_, [&](const File& file) {
    if (!file.for_now || file.last_at >= before) return false;
    // The video first: a description alone says what was let go, a video alone would look unfinished.
    if (::unlink(path(file, ".ximg").c_str()) != 0 && errno != ENOENT) return false;
    ::unlink(path(file, ".json").c_str());
    images_ -= file.images;
    --for_now_files_;
    return true;
  });
}

/// The end of the session is known now: of what was kept for now, the last part stays for good.
void Video::keep_the_end(std::int64_t from) noexcept {
  let_go(from);
  for (File& file : files_) {
    if (!file.for_now && file.described) continue;
    if (file.for_now && file.first_at < from) cut_front(file, from);  // if it cannot be, the whole file is kept
    file.for_now = false;
    if (synced(file)) describe(file);
  }
  for_now_files_ = 0;
}

/// Its bytes on the drive, before a description says what it holds: it was finished during the recording, unsynced.
bool Video::synced(const File& file) noexcept {
  const Descriptor one(::open(path(file, ".ximg").c_str(), O_RDONLY | O_CLOEXEC));
  if (one && ::fsync(one.get()) == 0) return true;
  failed(errno);
  return false;
}

/// Takes the images before that place off the front of a finished file, by writing the rest anew. If anything is
/// in the way the file stays as it is: too much is kept then, and nothing is lost.
void Video::cut_front(File& file, std::int64_t from) noexcept {
  if (!file.ahead) return;
  const std::filesystem::path whole = path(file, ".ximg"), rest = path(file, ".ximg.part");
  Descriptor out(::open(rest.c_str(), O_CREAT | O_TRUNC | O_WRONLY | O_CLOEXEC, 0644));
  std::ifstream in(whole, std::ios::binary);
  std::vector<std::byte> record(record_bytes_);
  File kept = file;
  kept.images = 0, kept.crc = {};
  int error = out ? 0 : errno;
  for (std::uint64_t n = 0; n < file.images && error == 0; ++n) {
    in.read(reinterpret_cast<char*>(record.data()), static_cast<std::streamsize>(record.size()));
    const auto header = in ? unpack_image_header(record) : std::nullopt;
    if (!header) {
      error = EIO;
      break;
    }
    const std::int64_t at = static_cast<std::int64_t>(header->pulse) + *file.ahead;
    if (kept.images == 0 && at < from) continue;
    error = write_to(out.get(), record).second;
    kept.crc.add(record);
    if (kept.images++ == 0) kept.first = *header, kept.first_at = at;
  }
  // On the drive before it takes the place of what it is cut from, and before its description says what it holds.
  if (out && error == 0 && ::fsync(out.get()) != 0) error = errno;
  out.reset();
  if (error == 0 && kept.images > 0 && std::rename(rest.c_str(), whole.c_str()) == 0) {
    images_ -= file.images - kept.images;
    file = kept;
    return;
  }
  ::unlink(rest.c_str());
  if (error != 0) failed(error);
}

}  // namespace xeyes
