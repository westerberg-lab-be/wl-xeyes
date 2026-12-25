// The order for one file, and what is there if it all ends at that point, however it ends:
//
//    1. the original is read once: its sum, and a packed copy under an unfinished name there      the original
//    2. that sum is not the one taken while it was recorded: it stays, and so says the log        the original
//    3. the copy is synced, let go from this PC's memory, read back, unpacked, compared           the original
//    4. it gets its name; its description says what it is; both and their folders are synced      the original, and a checked copy
//    5. the storage is looked up anew by its name: the same folder, its mark, this very copy      the original, and a checked copy
//    6. no session has begun, and the original is the very file that was read, untouched          the original, and a checked copy
//    7. it is removed                                                                             the checked copy
//
// Steps 5 to 7 follow on one another at once. A power cut loses only what was not synced, so nothing of 7 rests on it. A copy that
// is there from an earlier run counts for nothing until this run has read it: whoever was killed cannot say how far it got.
#include "xgaze/copy.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "held.hpp"
#include "packed.hpp"
#include "record_files.hpp"
#include "xgaze/camera.hpp"
#include "xgaze/version.hpp"

namespace xgaze {
namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

constexpr const char* kMark = "xeyes-lab-storage.json";
constexpr const char* kLog = "copies.jsonl";
constexpr const char* kDone = "DONE";
constexpr const char* kRecordings = "recordings.json";
constexpr const char* kSessionOver = "session_over.json";
constexpr const char* kUnrecordedWarn = "lamp_dim_band";  // `lamp_dim_band.<lab_ns>.json`
constexpr std::int64_t kAskNs = 500'000'000;  // whether a session has begun, at most this often while a file is copied

/// This file stays where it is, and the next one is tried.
struct Stays {
  std::string why;
};
/// Nothing further is tried.
struct Over {
  std::string why;
};

std::string in_words(int error) { return std::strerror(error); }
bool number(const std::string& name) {
  return !name.empty() && name[0] != '0' && std::all_of(name.begin(), name.end(), [](char c) { return c >= '0' && c <= '9'; });
}
bool ends(const std::string& name, std::string_view with) { return name.size() > with.size() && name.ends_with(with); }
std::int64_t lab_now() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

/// Which file this is, and whether anybody has touched it since. A write changes the last time whatever is done to the others.
struct Identity {
  dev_t drive;
  ino_t file;
  off_t size;
  std::int64_t written_ns, changed_ns;
  bool operator==(const Identity&) const = default;

  explicit Identity(const struct stat& is)
      : drive(is.st_dev), file(is.st_ino), size(is.st_size),
#ifdef __linux__
        written_ns(is.st_mtim.tv_sec * 1'000'000'000LL + is.st_mtim.tv_nsec),
        changed_ns(is.st_ctim.tv_sec * 1'000'000'000LL + is.st_ctim.tv_nsec) {
  }
#else
        written_ns(is.st_mtimespec.tv_sec * 1'000'000'000LL + is.st_mtimespec.tv_nsec),
        changed_ns(is.st_ctimespec.tv_sec * 1'000'000'000LL + is.st_ctimespec.tv_nsec) {
  }
#endif
  bool same_file(const Identity& other) const noexcept { return drive == other.drive && file == other.file; }
};

// Everything below a folder that was given is reached from that folder, one name at a time, and no link is followed. ------

std::optional<struct stat> look(int folder, const std::string& name) {
  struct stat is;
  if (fstatat(folder, name.c_str(), &is, AT_SYMLINK_NOFOLLOW) != 0) return std::nullopt;
  return is;
}
Identity identity(int fd) {
  struct stat is;
  if (fstat(fd, &is) != 0) throw Over{in_words(errno)};
  return Identity(is);
}
/// -1, and `errno`, if it is not a folder of its own.
int folder_in(int folder, const std::string& name) {
  return openat(folder, name.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}
int file_in(int folder, const std::string& name) {
  return openat(folder, name.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);  // not waiting for what is no file
}

std::vector<std::string> names(int folder) {
  std::vector<std::string> out;
  const std::unique_ptr<DIR, int (*)(DIR*)> list(fdopendir(folder_in(folder, ".")), closedir);
  if (!list) throw Over{"a folder cannot be listed: " + in_words(errno)};
  // Half a list would look like a recording with less in it.
  for (errno = 0; const dirent* one = readdir(list.get()); errno = 0) {
    const std::string name = one->d_name;
    if (name != "." && name != "..") out.push_back(name);
  }
  if (errno != 0) throw Over{"a folder cannot be listed: " + in_words(errno)};
  std::sort(out.begin(), out.end());
  return out;
}

/// Why something could not be opened or looked at, for a person.
std::string not_opened(int error) { return error == ELOOP || error == EMLINK ? "it is a link, and those are not followed" : in_words(error); }

/// A small file of JSON. **What could not be read is not damaged**: a right that is missing or a network that stumbles is put right, and it is whole.
struct Small {
  std::optional<Json> json;  ///< nothing if it is not there, or could not be read; null if it was read and makes no sense
  std::string unread;        ///< why it could not be read
};
Small small_in(int folder, const std::string& name) {
  const Descriptor file(file_in(folder, name));
  if (!file) return errno == ENOENT ? Small{} : Small{std::nullopt, not_opened(errno)};
  struct stat is;
  if (fstat(file.get(), &is) != 0) return {std::nullopt, in_words(errno)};
  if (!S_ISREG(is.st_mode)) return {std::nullopt, "it is no file"};
  if (is.st_size > 16 << 20) return {Json(nullptr), ""};
  std::vector<std::byte> bytes(static_cast<std::size_t>(is.st_size));
  try {
    const std::size_t size = read_from(file.get(), bytes);
    const auto* const text = reinterpret_cast<const char*>(bytes.data());
    Json out = Json::parse(text, text + size, nullptr, false);
    return {out.is_object() ? out : Json(nullptr), ""};
  } catch (const PackError& e) {
    return {std::nullopt, std::string("it ") + e.what()};
  }
}
/// The same where either is as bad; null too if it could not be read.
std::optional<Json> json_in(int folder, const std::string& name) {
  const Small said = small_in(folder, name);
  return said.unread.empty() ? said.json : std::optional<Json>(nullptr);
}

std::string text_of(const Json& json, const char* name) {
  const auto it = json.find(name);
  return it != json.end() && it->is_string() ? it->get<std::string>() : "";
}

std::optional<Sum> sum_of(const Json& json) {
  const auto bytes = json.find("bytes");
  const std::string crc = text_of(json, "crc32");
  if (bytes == json.end() || !bytes->is_number_unsigned() || crc.size() != 10 || !crc.starts_with("0x") ||
      crc.find_first_not_of("0123456789abcdef", 2) != std::string::npos) {
    return std::nullopt;
  }
  return Sum{bytes->get<std::uint64_t>(), static_cast<std::uint32_t>(std::stoul(crc.substr(2), nullptr, 16))};
}

Json program() { return {{"name", "wl-xeyes"}, {"version", version()}}; }

std::string some_hex() {
  std::random_device random;
  std::array<char, 9> text;
  std::snprintf(text.data(), text.size(), "%08x", static_cast<unsigned>(random()));
  return text.data();
}
/// What a file is called until it is whole and, if it is a copy, checked.
std::string unfinished(const std::string& name) { return name + "." + some_hex() + ".part"; }
bool is_unfinished(const std::string& name) {
  return ends(name, ".part") && name.size() > 14 && name[name.size() - 14] == '.' &&
         name.find_first_not_of("0123456789abcdef", name.size() - 13) == name.size() - 5;
}

// The lab's storage ---------------------------------------------------------------------------------------------------

/// The marked folder at or above `path`, and what its mark says.
std::optional<std::pair<fs::path, std::string>> marked(const fs::path& path) {
  for (fs::path at = path;; at = at.parent_path()) {
    const Descriptor folder(::open(at.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (folder) {
      const auto mark = json_in(folder.get(), kMark);
      if (mark && text_of(*mark, "format") == "xeyes-lab-storage" && !text_of(*mark, "id").empty()) {
        return std::pair{at, text_of(*mark, "id")};
      }
    }
    if (at == at.parent_path()) return std::nullopt;
  }
}

fs::path plain(const std::string& given) {
  const fs::path out = fs::absolute(given).lexically_normal();
  return out.has_filename() ? out : out.parent_path();
}
bool inside(const fs::path& one, const fs::path& other) {
  return std::mismatch(other.begin(), other.end(), one.begin(), one.end()).first == other.end();
}

class Lab {
 public:
  explicit Lab(const std::string& to) : to_(plain(to)) {
    const auto found = marked(to_);
    if (!found) {
      throw CopyError(to + ": no folder that is marked as the lab's storage, there or above it. Is the storage mounted? If this is it, "
                      "`xgaze-copy --mark` says so, once");
    }
    std::tie(root_, id_) = *found;
    if (root_ == to_) throw CopyError(to + ": the lab's storage itself. Say the place in it that this recording is to have");
    for (const fs::path& part : to_.lexically_relative(root_)) under_.push_back(part.string());
    folder_.reset(::open(root_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!folder_) throw CopyError(root_.string() + ": " + in_words(errno));
  }

  const fs::path& root() const noexcept { return root_; }
  const std::string& id() const noexcept { return id_; }
  int folder() const noexcept { return folder_.get(); }
  const std::vector<std::string>& under() const noexcept { return under_; }

  /// Whether the folder under this name is still the one this began with. A storage that went away leaves an empty one, and one that
  /// came back may be another.
  void still_there() const {
    const Descriptor now(::open(root_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!now) throw Over{"the lab's storage is not there any more: " + in_words(errno)};
    const auto mark = json_in(now.get(), kMark);
    if (!identity(now.get()).same_file(identity(folder_.get())) || !mark || text_of(*mark, "id") != id_) {
      throw Over{"under the lab's storage's name there is another folder now"};
    }
  }

  /// Opened again from its name on down, as whoever looks for it later will.
  std::optional<Identity> seen_anew(const std::vector<std::string>& path) const {
    Descriptor at(::open(root_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    for (std::size_t k = 0; at && k + 1 < path.size(); ++k) at.reset(folder_in(at.get(), path[k]));
    const auto is = at ? look(at.get(), path.back()) : std::nullopt;
    return is ? std::optional<Identity>(*is) : std::nullopt;
  }

 private:
  const fs::path to_;
  fs::path root_;
  std::string id_;
  std::vector<std::string> under_;
  Descriptor folder_;
};

// The copying ---------------------------------------------------------------------------------------------------------

class Copying {
 public:
  explicit Copying(const CopyOptions& options)
      : options_(options),
        threads_(options.threads > 0 ? options.threads : std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 2, 1, 8)),
        from_(here(options.from)),
        lab_(options.to) {
    if (marked(from_)) throw CopyError(options.from + ": marked as the lab's storage, so nothing is taken from it. Are --from and --to the wrong way round?");
    if (inside(fs::canonical(lab_.root()), from_)) throw CopyError("the lab's storage lies in the folder that is to be copied to it");
    folder_.reset(::open(from_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!folder_) throw CopyError(options.from + ": " + in_words(errno));
    if (look(folder_.get(), "storage.json")) {
      recordings_.push_back(std::make_unique<Recording>());
    } else {
      for (const std::string& name : names(folder_.get())) {
        if (!number(name)) continue;
        recordings_.push_back(std::make_unique<Recording>());
        recordings_.back()->name = name;
      }
      std::sort(recordings_.begin(), recordings_.end(), [](const auto& a, const auto& b) { return std::pair(a->name.size(), a->name) < std::pair(b->name.size(), b->name); });
    }
    if (recordings_.empty()) throw CopyError(options.from + ": no recording's storage folder, nor one with numbered recordings in it");
    if (recording()) throw CopyError("a session is being recorded on this drive. Nothing is copied until it has ended");
    for (const auto& one : recordings_) {
      one->here.reset(folder_in(folder_.get(), one->name.empty() ? "." : one->name));
      if (!one->here) throw CopyError(one->name + ": " + in_words(errno));
      if (try_lock(one->here.get(), LOCK_EX)) continue;
      throw CopyError(options.from + (one->name.empty() ? "" : "/" + one->name) + ": somebody has it: another copy is running, or it is being recorded");
    }
    known_version();
    if (identity(folder_.get()).drive == identity(lab_.folder()).drive) {
      say("NOTE: the lab's storage is on the same drive as the recording. A copy there is lost with the drive");
    }
  }

  CopyCounts run() {
    try {
      for (const auto& one : recordings_) copy(*one);
      if (!options_.session.empty()) done();
    } catch (const Over& over) {
      stopped(over.why);
    } catch (const std::exception& e) {
      stopped(e.what());
    }
    if (!options_.session.empty() && !counts_.done && counts_.not_done.empty() && !counts_.stopped.empty()) {
      not_done("the copying stopped: " + counts_.stopped);
    }
    return counts_;
  }

 private:
  struct Recording {
    std::string name;  // under the folder that was given; empty, it is that folder
    Descriptor here, here_video, there, there_video;
    std::vector<std::string> path;  // of `there`, from the lab's storage on down
    std::string id;
    Json stored;  // storage.json as the lab's storage has it
    std::string called(const std::string& file) const { return name.empty() ? file : name + "/" + file; }
  };
  struct File {
    std::string name;
    bool video = false;
    std::optional<Sum> said;  // as it was recorded; nothing for a file that a killed program left unfinished
    Json about;
    /// Packed or as it is, what the lab's storage has it as.
    std::string stored_as() const { return video ? name.substr(0, name.size() - 5) + ".ximz" : name; }
    std::string description() const { return name.substr(0, name.size() - 5) + ".json"; }
  };

  static fs::path here(const std::string& from) {
    std::error_code error;
    const fs::path out = fs::canonical(from, error);
    if (error) throw CopyError(from + ": " + error.message());
    return out;
  }

  // Whether this program knows the version ------------------------------------------------------------------------------

  static constexpr std::string_view kAside = "-damaged";
  static constexpr const char* kMakeReadable =
      "It has to be a file or folder of its own, not a link, that this program may read. Make it so and run this again. Nothing is lost while it waits";
  enum class Version { known, other, unsaid };
  static Version version_of(const Json& said, const std::string& format) {
    const auto version = said.is_object() ? said.find("version") : said.end();
    if (version == said.end() || text_of(said, "format").empty()) return Version::unsaid;
    if (*version == 1 && text_of(said, "format") == format) return Version::known;
    return version->is_number_integer() ? Version::other : Version::unsaid;
  }
  /// Why a file of that name stops the session, and what a person can do; empty if it does not. One that is not there says nothing: that
  /// recording was not begun. `set_aside`: what to do about one that is damaged.
  static std::string not_known(const Small& file, const std::string& called, const std::string& format, const std::string& set_aside) {
    if (!file.unread.empty()) return called + " could not be read: " + file.unread + ". " + kMakeReadable;
    const std::optional<Json>& said = file.json;
    if (!said || version_of(*said, format) == Version::known) return "";
    if (version_of(*said, format) == Version::other) {
      return called + " is " + text_of(*said, "format") + " version " + said->at("version").dump() + ", and this program knows " + format +
             " version 1 only. Copy this session with the newer xgaze-copy, which knows that version. Nothing is lost while it waits";
    }
    return called + " is damaged: it makes no sense, or does not say of which version it is. " + set_aside;
  }
  /// The same for a video's description. A damaged one stops nothing: it keeps its own file here, and nobody goes by it on the lab's storage.
  static std::string description_not_known(const Small& file, const std::string& called) {
    if (file.unread.empty() && file.json && version_of(*file.json, "xeyes-video") != Version::other) return "";
    return not_known(file, called, "xeyes-video", "");
  }
  static std::string if_storage(const fs::path& folder) {
    return "Nothing is lost while " + folder.string() + " stays. To let the session's other recordings go, give that folder a name that is no number, as " +
           folder.filename().string() + std::string(kAside) + ", and keep it. DONE is then not written";
  }
  static std::string if_live(const fs::path& folder) {
    return "Nothing is lost while " + folder.string() + " stays as it is. Without --session the video can be sent all the same. DONE is then not written";
  }
  std::string if_there(const Recording& r) const {
    fs::path folder = plain(options_.to);
    if (!r.name.empty()) folder /= r.name;
    return "What was copied there earlier may be nowhere else. Give " + folder.string() +
           " another name, keep it, and run this again. DONE is then not written if a file has gone from here already";
  }

  /// **Another version of the files has rules of its own for what may be removed and when `DONE` is written.** So one file of the session that
  /// says another, or does not say which, stops it all, before anything is written, there or here. So does what cannot be looked at: **only what
  /// is not there may be passed over** (pitfall P59).
  void known_version() const {
    const auto refuse = [](const std::string& why) {
      if (!why.empty()) throw CopyError(why);
    };
    // -1 if it is not there.
    const auto opened = [](int in, const std::string& name, const std::string& called) {
      const int folder = folder_in(in, name);
      if (folder >= 0 || errno == ENOENT) return folder;
      const int error = errno;
      const auto is = look(in, name);  // of a link the system says only that it is no folder
      throw CopyError(called + " cannot be looked at, so nothing says of which version it is: " + not_opened(is && S_ISLNK(is->st_mode) ? ELOOP : error) + ". " +
                      kMakeReadable);
    };
    const auto descriptions = [&](int video, const std::string& called) {
      for (const std::string& name : names(video)) {
        if (ends(name, ".json")) refuse(description_not_known(small_in(video, name), called + name));
      }
    };
    std::map<std::string, Json> stored, live;  // by the recordings' numbers
    const auto numbered = [&](const fs::path& in, const std::string& file, const std::string& format, std::string (*set_aside)(const fs::path&),
                              std::map<std::string, Json>& read) {
      const Descriptor folder(::open(in.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
      if (!folder) throw CopyError(in.string() + " cannot be opened, so nothing says of which version its recordings are: " + in_words(errno));
      bool any = false;
      for (const std::string& name : names(folder.get())) {
        if (!number(name)) continue;
        any = true;
        const Descriptor one(opened(folder.get(), name, (in / name).string()));
        if (!one) continue;  // it went while it was looked at
        const Small said = small_in(one.get(), file);
        refuse(not_known(said, name + "/" + file, format, set_aside(in / name)));
        if (said.json) read[name] = *said.json;
      }
      return any;
    };
    const std::string own = from_.filename().string();
    const bool alone = recordings_.front()->name.empty();  // one recording's own folder: the others of its session lie beside it
    if (alone) {
      const Small said = small_in(folder_.get(), "storage.json");
      refuse(not_known(said, own + "/storage.json", "xeyes-storage", if_storage(from_)));
      if (said.json) stored[own] = *said.json;
    }
    if (!alone || number(own)) numbered(alone ? from_.parent_path() : from_, "storage.json", "xeyes-storage", if_storage, stored);
    for (const auto& r : recordings_) {
      if (const Descriptor video(opened(r->here.get(), "video", r->called("video"))); video) descriptions(video.get(), r->called("video/"));
      std::vector<std::string> path = lab_.under();
      if (!r->name.empty()) path.push_back(r->name);
      Descriptor at(fcntl(lab_.folder(), F_DUPFD_CLOEXEC, 0));
      fs::path called = lab_.root();
      for (const std::string& part : path) {
        if (at) at.reset(opened(at.get(), part, "on the lab's storage, " + (called /= part).string()));
      }
      if (!at) continue;
      refuse(not_known(small_in(at.get(), "storage.json"), "on the lab's storage, " + r->called("storage.json"), "xeyes-storage", if_there(*r)));
      const Descriptor video(opened(at.get(), "video", "on the lab's storage, " + (called / "video").string()));
      if (video) descriptions(video.get(), "on the lab's storage, " + r->called("video/"));
    }
    if (options_.session.empty()) {
      say("NOTE: without --session nobody looked at the session's own files, live.json, nor is DONE written");
      return;
    }
    if (!numbered(options_.session, "live.json", "xeyes-files", if_live, live)) {
      throw CopyError(options_.session + ": no recording in it, so it is not the session's folder. Say the one that holds 1, 2, ...");
    }
    same_session(stored, live);
  }
  /// **What is plainly another session's folder is refused before anything goes**: its live.json would vouch for a version it knows nothing of.
  /// A recording without its live.json is none of that: its program ended before the recording began.
  void same_session(const std::map<std::string, Json>& stored, const std::map<std::string, Json>& live) const {
    const auto refuse = [&](const std::string& why) { throw CopyError(options_.session + " is another session's folder: " + why + ". Say the one this recording was made in"); };
    std::set<std::string> recordings, sessions;
    for (const auto& [name, said] : live) recordings.insert(text_of(said, "recording")), sessions.insert(text_of(said, "session"));
    for (const auto& [name, said] : stored) {
      const std::string id = text_of(said, "recording"), session = text_of(said, "session");
      if (id.empty() || recordings.contains(id)) continue;
      if (const auto its = live.find(name); its != live.end()) {
        refuse("its recording " + name + " is " + text_of(its->second, "recording") + ", and the one here is " + id);
      }
      if (!number(name) && !live.empty()) refuse("it holds no recording " + id);
      if (!session.empty() && !live.empty() && !sessions.contains(session)) refuse("it is not of session " + session);
    }
  }
  /// The same of what was read again, just before something rests on it.
  static void still_known(const std::string& why) {
    if (!why.empty()) throw Over{why};
  }

  void stopped(const std::string& why) {
    counts_.stopped = why;
    if (log_to_) note(*log_to_, {{"event", "stopped"}, {"why", why}});
    say("STOPPED: " + why + ". What was not checked is still here");
  }
  void say(const std::string& line) const {
    if (options_.say) options_.say(line);
  }

  // Whether a session is being recorded ---------------------------------------------------------------------------------

  /// To this recording, to another of the same session, or to any on this drive whose storage root is above.
  bool recording() const {
    const auto recorded = [](const fs::path& path, std::optional<dev_t> drive = std::nullopt) {
      const Descriptor folder(::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
      struct stat is;
      if (!folder || fstat(folder.get(), &is) != 0 || (drive && is.st_dev != *drive)) return false;
      return holder_of(folder.get()) == Held::recorder;
    };
    const dev_t drive = identity(folder_.get()).drive;
    for (fs::path at = from_;; at = at.parent_path()) {
      if (recorded(at, drive)) return true;
      if (at == at.parent_path()) break;
    }
    const auto numbered = [&](const fs::path& in) {
      std::error_code error;
      for (const auto& one : fs::directory_iterator(in, error)) {
        if (number(one.path().filename().string()) && recorded(one.path())) return true;
      }
      return false;
    };
    return numbered(from_) || (number(from_.filename().string()) && numbered(from_.parent_path()));
  }
  void go_on(bool now = false) {
    const std::int64_t at = real_clock().now();
    if (!now && at - asked_ns_ < kAskNs) return;
    asked_ns_ = at;
    if (recording()) throw Over{"a session has begun on this drive, and nothing is copied during one. Run this again when it has ended"};
  }

  // What is written on the lab's storage ---------------------------------------------------------------------------------

  [[noreturn]] static void lab_failed(int error) {
    throw Over{error == ENOSPC || error == EDQUOT || error == EFBIG ? "the lab's storage is full: " + in_words(error)
                                                                    : "the lab's storage cannot be written: " + in_words(error)};
  }
  static void write_all(int fd, std::span<const std::byte> bytes) {
    if (const int error = write_to(fd, bytes).second) lab_failed(error);
  }
  /// On the drive, not on its way there. (On a Mac the drive itself may still hold it in memory; the recording PC is none.)
  static void sync(int fd) {
    if (fsync(fd) != 0) lab_failed(errno);
  }
  /// So that a name is on the drive too. Some network storages sync no folders, and say so: they keep names at once.
  static void sync_folder(int fd) {
    if (fsync(fd) != 0 && errno != EINVAL && errno != ENOTSUP) lab_failed(errno);
  }
  /// Takes an unfinished file away again, if it is not given its name.
  struct Part {
    int folder;
    std::string name;
    ~Part() {
      if (!name.empty()) unlinkat(folder, name.c_str(), 0);
    }
  };

  /// A whole small file at once, in place of any that is there.
  static void put(int folder, const std::string& name, const Json& json) {
    Part part{folder, unfinished(name)};
    const Descriptor file(openat(folder, part.name.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0644));
    if (!file) lab_failed(errno);
    const std::string text = json.dump(1) + "\n";
    write_all(file.get(), std::as_bytes(std::span(text)));
    sync(file.get());
    const Descriptor back(file_in(folder, part.name));
    std::vector<std::byte> bytes(text.size() + 1);
    if (!back) lab_failed(errno);
    forget_cached(back.get());
    if (read_from(back.get(), bytes) != text.size() || std::memcmp(bytes.data(), text.data(), text.size()) != 0) {
      throw Over{"the lab's storage does not give back what was written to it"};
    }
    if (renameat(folder, part.name.c_str(), folder, name.c_str()) != 0) lab_failed(errno);
    part.name.clear();
    sync_folder(folder);
  }

  int made(int in, const std::string& name) {
    if (const int there = folder_in(in, name); there >= 0) return there;
    if (errno != ENOENT) throw Over{name + " on the lab's storage is a link, or no folder. It is not followed"};
    if (mkdirat(in, name.c_str(), 0755) != 0 && errno != EEXIST) lab_failed(errno);
    sync_folder(in);
    const int there = folder_in(in, name);
    if (there < 0) lab_failed(errno);
    return there;
  }

  // One recording -------------------------------------------------------------------------------------------------------

  void note(Recording& r, Json line) const {
    Json whole{{"lab_ns", lab_now()}};
    whole.update(line);
    const Descriptor file(openat(r.here.get(), kLog, O_CREAT | O_APPEND | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0644));
    const std::string text = whole.dump(-1, ' ', false, Json::error_handler_t::replace) + "\n";
    // A full drive is no reason to keep what fills it: then it is only said.
    if (!file || write_to(file.get(), std::as_bytes(std::span(text))).second != 0 || fsync(file.get()) != 0) {
      say(std::string("NOTE: ") + kLog + " could not be written here: " + in_words(errno));
    }
  }
  void stays(Recording& r, const std::string& file, const std::string& why) {
    ++counts_.kept;
    note(r, {{"event", "kept"}, {"file", file}, {"why", why}});
    say("KEPT " + r.called(file) + ": " + why);
  }

  void copy(Recording& r) {
    log_to_ = &r;
    const Small read = small_in(r.here.get(), "storage.json");
    still_known(not_known(read, r.called("storage.json"), "xeyes-storage", if_storage(r.name.empty() ? from_ : from_ / r.name)));
    const std::optional<Json>& said = read.json;
    if (!said) {
      const std::uint64_t some = recorded_in(r.here.get());
      if (some == 0) return say((r.name.empty() ? "here" : r.name) + ": no recording was begun in it");
      return stays(r, "storage.json", "it is gone, so nothing says what this recording is. Its " + std::to_string(some) + " files of video and patches are still here");
    }
    r.id = text_of(*said, "recording");
    if (r.id.empty()) return stays(r, "storage.json", "it does not say what this recording is");
    const bool closed = said->contains("closed") && said->at("closed").is_object();
    go_on(true);
    r.path = lab_.under();
    if (!r.name.empty()) r.path.push_back(r.name);
    r.there.reset(fcntl(lab_.folder(), F_DUPFD_CLOEXEC, 0));
    for (const std::string& part : r.path) r.there.reset(made(r.there.get(), part));
    if (!its_place(r, *said)) return;
    r.there_video.reset(made(r.there.get(), "video"));
    for (const int folder : {r.there.get(), r.there_video.get()}) {
      for (const std::string& name : names(folder)) {
        if (!is_unfinished(name)) continue;
        unlinkat(folder, name.c_str(), 0);
      }
    }

    r.here_video.reset(folder_in(r.here.get(), "video"));
    if (!r.here_video) return stays(r, "video", "no folder of its own: " + in_words(errno));
    if (!closed) say((r.name.empty() ? std::string("this recording") : r.name) + " was never closed: its program was killed. What it left is copied all the same");
    const std::uint64_t kept = counts_.kept, checked = counts_.checked;
    for (const File& file : files(r, *said, closed)) {
      go_on(true);
      try {
        copy(r, file);
      } catch (const Stays& s) {
        stays(r, file.video ? "video/" + file.name : file.name, s.why);
      }
    }
    const bool whole = counts_.kept == kept && gone_before_are_there(r);
    if (whole && (counts_.checked > checked || !r.stored["copied"]["whole"].get<bool>())) {
      r.stored["copied"]["whole"] = true;
      r.stored["copied"]["lab_ns"] = lab_now();
      lab_.still_there();
      put(r.there.get(), "storage.json", r.stored);
    }
  }

  /// How many files there hold something that was recorded.
  static std::uint64_t recorded_in(int folder) {
    std::uint64_t count = 0;
    const auto holds = [&](int in, const std::string& name) {
      const auto is = look(in, name);
      count += is && (!S_ISREG(is->st_mode) || is->st_size > 0);
    };
    holds(folder, "patches.bin");
    const Descriptor video(folder_in(folder, "video"));
    if (!video) return count + (errno != ENOENT);
    for (const std::string& name : names(video.get())) {
      if (ends(name, ".ximg")) holds(video.get(), name);
    }
    return count;
  }

  /// Whether the place on the lab's storage is this recording's; if it is nobody's yet, it becomes so.
  bool its_place(Recording& r, const Json& said) {
    const Small read = small_in(r.there.get(), "storage.json");
    const std::optional<Json>& there = read.json;
    still_known(not_known(read, "on the lab's storage, " + r.called("storage.json"), "xeyes-storage", if_there(r)));
    if (there) {
      if (text_of(*there, "recording") != r.id || !there->contains("copied") || !there->at("copied").is_object()) {
        stays(r, "storage.json", "another recording has this place on the lab's storage");
        return false;
      }
      r.stored = *there;
      return true;
    }
    for (const std::string& name : names(r.there.get())) {
      if (is_unfinished(name)) continue;
      stays(r, "storage.json", "something else has this place on the lab's storage: " + name);
      return false;
    }
    r.stored = said;
    r.stored["copied"] = {{"whole", false}, {"lab_ns", nullptr}, {"program", program()}, {"patches.bin", nullptr}};
    put(r.there.get(), "storage.json", r.stored);
    return true;
  }

  /// What there is to copy; the rest is named and left.
  std::vector<File> files(Recording& r, const Json& said, bool closed) {
    std::vector<File> out;
    std::vector<std::string> others;
    for (const std::string& name : names(r.here.get())) {
      if (name == "patches.bin") {
        out.push_back({.name = name, .said = closed && said.at("closed").contains(name) ? sum_of(said.at("closed").at(name)) : std::nullopt, .about = {}});
        if (closed && !out.back().said) {
          stays(r, name, "nothing says what it held when it was recorded");
          out.pop_back();
        }
      } else if (name != "storage.json" && name != "video" && name != kLog) {
        others.push_back(name);
      }
    }
    for (const std::string& name : names(r.here_video.get())) {
      const bool left = name.starts_with("left-");
      if (!(left || name.starts_with("right-")) || !(ends(name, ".ximg") || ends(name, ".json"))) {
        others.push_back("video/" + name);
        continue;
      }
      if (!ends(name, ".ximg")) continue;
      File file{.name = name, .video = true, .said = std::nullopt, .about = {}};
      const Small read = small_in(r.here_video.get(), file.description());
      still_known(description_not_known(read, r.called("video/" + file.description())));
      if (const auto& about = read.json) {
        file.about = *about;
        file.said = sum_of(*about);
        if (!file.said || text_of(*about, "recording") != r.id || text_of(*about, "file") != name) {
          stays(r, "video/" + name, "its description is damaged, or is another file's");
          continue;
        }
      } else {
        file.about = {{"format", "xeyes-video"}, {"version", 1}, {"recording", r.id}, {"file", name}, {"eye", left ? "left" : "right"}, {"finished", false}};
      }
      out.push_back(std::move(file));
    }
    for (const std::string& name : others) say("left where it is, as nothing a recording is made of: " + r.called(name));
    return out;
  }

  /// What went in an earlier run: whether its copy is where that run put it.
  bool gone_before_are_there(Recording& r) {
    bool all = true;
    const auto missing = [&](const std::string& file) {
      stays(r, file, "it is not here, and no checked copy of it is on the lab's storage");
      all = false;
    };
    const auto there = [&](int folder, const std::string& name, const Json& said) {
      const auto is = look(folder, name);
      return is && said.is_object() && said.contains("bytes") && said.at("bytes") == static_cast<std::uint64_t>(is->st_size);
    };
    if (!there(r.there.get(), "patches.bin", r.stored["copied"]["patches.bin"])) missing("patches.bin");
    for (const std::string& name : names(r.here_video.get())) {
      const std::string stem = name.substr(0, name.size() - 5);
      if (!ends(name, ".json") || look(r.here_video.get(), stem + ".ximg")) continue;
      const auto about = json_in(r.here_video.get(), name);
      if (about && text_of(*about, "kept") == "for now") continue;  // the recorder let its video go, and was killed over it
      const auto copied = json_in(r.there_video.get(), name);
      if (!copied || !copied->contains("packed") || !there(r.there_video.get(), stem + ".ximz", copied->at("packed"))) missing("video/" + stem + ".ximg");
    }
    return all;
  }


  // The session's DONE ----------------------------------------------------------------------------------------------------

  void not_done(const std::string& why) {
    counts_.not_done = why;
    say("DONE is not written: " + why);
  }

  /// A recording's folder that a person gave the name `if_storage` says, here or beside the one recording that was given; empty if there is none.
  std::string set_aside() const {
    const auto in = [](const fs::path& path) -> std::string {
      const Descriptor folder(::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
      if (!folder) throw Over{path.string() + " cannot be opened: " + in_words(errno)};
      for (const std::string& name : names(folder.get())) {
        if (ends(name, kAside) && number(name.substr(0, name.size() - kAside.size()))) return (path / name).string();
      }
      return "";
    };
    const bool alone = recordings_.front()->name.empty();
    if (!alone) return in(from_);
    return number(from_.filename().string()) ? in(from_.parent_path()) : "";
  }

  /// A file's bytes as they lie, and their BLAKE3, read now.
  static Json hashed(int folder, const std::string& name) {
    const Descriptor file(file_in(folder, name));
    struct stat is;
    if (!file || fstat(file.get(), &is) != 0 || !S_ISREG(is.st_mode)) throw Over{name + ": cannot be read for its sum: " + in_words(errno)};
    forget_cached(file.get());
    Blake3 hash;
    std::vector<std::byte> bytes(8 << 20);
    std::uint64_t size = 0;
    try {
      while (const std::size_t got = read_from(file.get(), bytes)) hash.add(std::span<const std::byte>(bytes).first(got)), size += got;
    } catch (const PackError& e) {
      throw Over{name + ": " + e.what()};
    }
    return {{"bytes", size}, {"blake3", hash.hex()}};
  }

  /// Every file in a folder and the folders in it, by its path from there: "video/left-0001.ximz". **What is no file stops DONE**: it
  /// lists files only, and says nothing of a link.
  static void hash_all(int folder, const std::string& under, Json& out, const std::function<bool(const std::string&)>& wanted,
                       const std::function<Json(int, const std::string&, const std::string&)>& sum) {
    for (const std::string& name : names(folder)) {
      const std::string path = under.empty() ? name : under + "/" + name;
      const auto is = look(folder, name);
      if (!is) throw Over{path + ": it went while it was looked at"};
      if (S_ISDIR(is->st_mode)) {
        const Descriptor inside(folder_in(folder, name));
        if (!inside) throw Over{path + ": " + in_words(errno)};
        hash_all(inside.get(), path, out, wanted, sum);
      } else if (!wanted(path)) {
        continue;
      } else if (S_ISREG(is->st_mode)) {
        out[path] = sum(folder, name, path);
      } else {
        throw Over{path + ": no file, and not followed"};
      }
    }
  }

  /// Whether that recording's last line of events says the session is over: wl-xcon's word (`docs/contracts/control.md`).
  static bool says_over(int folder) {
    const Descriptor file(file_in(folder, "events.jsonl"));
    if (!file) return false;
    std::string text;
    std::vector<std::byte> some(1 << 20);
    while (const std::size_t got = read_from(file.get(), some)) text.append(reinterpret_cast<const char*>(some.data()), got);
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
      if (line.find("\"session_over\"") == std::string::npos) continue;
      const Json one = Json::parse(line, nullptr, false);
      if (one.is_object() && text_of(one, "event") == "session_over") return true;
    }
    return false;
  }

  /// The highest-numbered recording that `session_over.json` in the session's folder says is the session's last, or before it; nothing if
  /// it is not there or is not ours (`write_session_over`).
  static std::optional<std::uint32_t> over_after(int session) {
    const auto said = json_in(session, kSessionOver);
    if (!said || !said->is_object() || text_of(*said, "format") != "xeyes-session-over" || text_of(*said, "event") != "session_over") return std::nullopt;
    const auto after = said->find("after");
    if (after == said->end() || !after->is_number_unsigned()) return std::nullopt;
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(after->get<std::uint64_t>(), 0xFFFFFFFF));
  }

  /// The stored files of one recording, as they lie on the lab's storage: its patches and its packed video. **Each sum is the one taken when
  /// the file was read back after its copy**, in this run or an earlier one, while its size there is still the one it had then; a file
  /// with no such sum is read now. A file damaged since without a change of size keeps its earlier sum here: `files.check_done` reads
  /// every byte again.
  Json stored_sums(Recording& r) {
    Json out = Json::object();
    const Json& copied = r.stored["copied"];
    hash_all(r.there.get(), "", out, [](const std::string& path) { return path == "patches.bin" || (path.starts_with("video/") && ends(path, ".ximz")); },
             [&](int folder, const std::string& name, const std::string& path) -> Json {
               go_on();
               const auto is = look(folder, name);
               const auto size = static_cast<std::uint64_t>(is ? is->st_size : -1);
               const Json* known = nullptr;
               std::optional<Json> about;
               if (path == "patches.bin") {
                 known = copied.contains("patches.bin") && copied["patches.bin"].is_object() ? &copied["patches.bin"] : nullptr;
               } else if ((about = json_in(folder, name.substr(0, name.size() - 5) + ".json")) && about->is_object() && about->contains("packed")) {
                 known = &about->at("packed");
               }
               if (known && known->contains("blake3") && known->at("blake3").is_string() && known->contains("bytes") && known->at("bytes") == size) {
                 return {{"bytes", size}, {"blake3", known->at("blake3")}};
               }
               return hashed(folder, name);
             });
    return out;
  }

  /// `DONE` in the session's folder: once the session is over and each of its recordings is whole on the lab's storage. **Written once and
  /// never again**, whole or not at all: under another name first, and then given its own only if nothing has it. A recording still being
  /// recorded is never whole there: the run refused the drive, or did not copy it.
  void done() {
    const Descriptor session(::open(options_.session.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!session) return not_done(options_.session + ": " + in_words(errno));
    if (const auto there = look(session.get(), kDone)) {
      // A run killed between DONE's second name and taking its first away left that one: the same file, which DONE does not list.
      for (const std::string& name : names(session.get())) {
        const auto part = is_unfinished(name) && name.starts_with(std::string(kDone) + ".") ? look(session.get(), name) : std::nullopt;
        if (part && part->st_dev == there->st_dev && part->st_ino == there->st_ino) unlinkat(session.get(), name.c_str(), 0);
      }
      return say("DONE is there already, and is never written again");
    }
    // What a killed run of this left unfinished is no file of the session: it is neither summed nor listed.
    for (const std::string& name : names(session.get())) {
      for (const char* const own : {kDone, kRecordings, kSessionOver, kUnrecordedWarn}) {
        if (is_unfinished(name) && name.starts_with(std::string(own) + ".")) unlinkat(session.get(), name.c_str(), 0);
      }
    }
    if (counts_.kept > 0) return not_done("not every file is on the lab's storage, checked: see KEPT above");
    if (const std::string aside = set_aside(); !aside.empty()) return not_done(aside + " was set aside, and what is in it is not on the lab's storage");
    std::set<std::uint32_t> numbers;
    for (const std::string& name : names(session.get())) {
      if (number(name) && name.size() <= 9) numbers.insert(static_cast<std::uint32_t>(std::stoul(name)));
    }
    if (numbers.empty()) return not_done(options_.session + ": no recording in it");
    Json recordings = Json::array();
    std::optional<std::uint32_t> last;  // the highest that was begun
    std::string id_of_session;
    for (std::uint32_t n = 1; n <= *numbers.rbegin(); ++n) {
      const std::string name = std::to_string(n);
      Json one{{"number", n}};
      if (!numbers.contains(n)) {
        one["state"] = "missing", one["why"] = "no folder of this number in the session: none was begun under it, or it was taken away";
        recordings.push_back(std::move(one));
        continue;
      }
      const Descriptor folder(folder_in(session.get(), name));
      if (!folder) return not_done(name + ": no folder of its own: " + in_words(errno));
      const Small read = small_in(folder.get(), "live.json");
      still_known(not_known(read, name + "/live.json", "xeyes-files", if_live(fs::path(options_.session) / name)));
      const std::optional<Json>& live = read.json;
      if (!live) {
        one["state"] = "empty", one["why"] = "its folder holds no live.json: its program ended before the recording began";
        recordings.push_back(std::move(one));
        continue;
      }
      const std::string id = text_of(*live, "recording");
      const auto r = std::find_if(recordings_.begin(), recordings_.end(), [&](const auto& c) { return !id.empty() && c->id == id && c->there; });
      if (r == recordings_.end()) return not_done("recording " + name + " (" + id + ") is not among those copied here, from " + options_.from);
      const Json& copied = (*r)->stored["copied"];
      if (!copied.is_object() || copied.value("whole", false) != true) return not_done("recording " + name + " is not whole on the lab's storage yet");
      last = n;
      if (const Json its = live->value("session", Json(nullptr)); its.is_string()) id_of_session = its.get<std::string>();
      one["state"] = "whole", one["why"] = nullptr, one["recording"] = id;
      one["closed"] = live->contains("closed") && live->at("closed").is_object();
      Json here = Json::object();
      hash_all(folder.get(), "", here, [](const std::string&) { return true; }, [this](int in, const std::string& file, const std::string&) {
        go_on();
        return hashed(in, file);
      });
      std::string path;
      for (const std::string& part : (*r)->path) path += (path.empty() ? "" : "/") + part;
      one["session_files"] = std::move(here);
      one["stored"] = {{"path", path}, {"files", stored_sums(**r)}};
      recordings.push_back(std::move(one));
    }
    if (!last) return not_done("no recording of the session was begun");
    const Descriptor newest(folder_in(session.get(), std::to_string(*last)));
    // In its last recording's events, or, where no recording could take it, in the session's own folder for those up to `after`.
    if (const auto after = over_after(session.get()); !(newest && says_over(newest.get())) && !(after && *after >= *last)) {
      return not_done("wl-xcon has not said that the session is over: recording " + std::to_string(*last) + " has no session_over" +
                      (after ? ", and session_over.json is for recordings up to " + std::to_string(*after) + " only" : ""));
    }
    lab_.still_there();
    const Json record{{"format", "xeyes-recordings"},
                      {"version", 1},
                      {"session", id_of_session.empty() ? Json(nullptr) : Json(id_of_session)},
                      {"lab_ns", lab_now()},
                      {"program", program()},
                      {"sums", "BLAKE3, its 32 bytes in hex, of each file's bytes as they lie: of video as it is stored, packed"},
                      {"session_folder", fs::canonical(options_.session).string()},
                      {"storage", {{"root", lab_.root().string()}, {"id", lab_.id()}}},
                      {"recordings", std::move(recordings)}};
    // recordings.json first, and listed in DONE like any other file; DONE last, once every file it lists is in place.
    write_file(session.get(), kRecordings, record.dump(1) + "\n", false);
    write_done(session.get());
  }

  /// A file of the session's folder whole or not at all: under another name first, synced, and then given its own. `once`: only if nothing
  /// has that name; otherwise it replaces what is there, which is only ever what an earlier run of this wrote.
  /// Returns false if `once` and the name is had.
  bool write_file(int session, const std::string& name, const std::string& text, bool once) {
    Part part{session, unfinished(name)};
    const auto failed = [&](int error) { throw Over{name + " cannot be written: " + in_words(error)}; };
    const Descriptor file(openat(session, part.name.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0644));
    if (!file) failed(errno);
    if (const int error = write_to(file.get(), std::as_bytes(std::span(text))).second) failed(error);
    if (fsync(file.get()) != 0) failed(errno);
    if (once) {
      // A second name for the same file, which fails if the name is had: no DONE is ever written over.
      if (linkat(session, part.name.c_str(), session, name.c_str(), 0) != 0) {
        if (errno == EEXIST) return false;
        failed(errno);
      }
      unlinkat(session, part.name.c_str(), 0);
    } else if (renameat(session, part.name.c_str(), session, name.c_str()) != 0) {
      failed(errno);
    }
    part.name.clear();
    fsync(session);
    return true;
  }

  /// A YAML string that reads back as itself: in double quotes, with what is no plain text written out.
  static std::string quoted(const std::string& text) {
    constexpr const char* hex = "0123456789abcdef";
    std::string out = "\"";
    for (const unsigned char c : text) {
      if (c == '"' || c == '\\') {
        out += '\\';
        out += static_cast<char>(c);
      } else if (c < 0x20 || c == 0x7f) {
        out += "\\x";
        out += hex[c >> 4];
        out += hex[c & 15];
      } else {
        out += static_cast<char>(c);
      }
    }
    return out + "\"";
  }

  /// Now, with its offset, in ISO 8601: UTC, so "+00:00".
  static std::string iso_now() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count() % 1'000'000;
    std::tm utc{};
    gmtime_r(&seconds, &utc);
    char text[128];  // room for every int, as GCC counts them, though a real date needs 32
    std::snprintf(text, sizeof text, "%04d-%02d-%02dT%02d:%02d:%02d.%06ld+00:00", utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour,
                  utc.tm_min, utc.tm_sec, static_cast<long>(micros));
    return text;
  }

  /// `DONE` is wl-xsavefile's DoneMarker, version 1: YAML, and every file of the session's folder but DONE itself with its bytes and BLAKE3.
  /// Written once, last, and never again.
  void write_done(int session) {
    Json sums = Json::object();
    hash_all(session, "", sums, [](const std::string& path) { return path != kDone; },
             [this](int in, const std::string& file, const std::string&) {
               go_on();
               return hashed(in, file);
             });
    std::string text = "schema_version: 1\nsystem: xeyes\ntransfer_finished_at: " + iso_now() + "\nfiles:\n";
    for (const auto& [path, sum] : sums.items()) {
      text += "- path: " + quoted(path) + "\n  bytes: " + std::to_string(sum["bytes"].get<std::uint64_t>()) +
              "\n  blake3: " + quoted(sum["blake3"].get<std::string>()) + "\n";
    }
    if (!write_file(session, kDone, text, true)) return say("DONE is there already, and is never written again");
    counts_.done = true;
    say("DONE written: " + (fs::path(options_.session) / kDone).string());
  }

  // One file ------------------------------------------------------------------------------------------------------------

  /// Read from the lab's storage, and not from what this PC remembers of it. `stored` is the BLAKE3 of its bytes as they lie there.
  Sum read_back(int fd, bool packed, std::string& stored) {
    forget_cached(fd);
    if (lseek(fd, 0, SEEK_SET) != 0) lab_failed(errno);
    const auto between = [this] { go_on(); };
    Blake3 hash;
    const Tap tap = [&](std::span<const std::byte> bytes) { hash.add(bytes); };
    const Sum out = packed ? unpacked_sum(fd, threads_, between, tap) : plain_sum(fd, between, tap);
    stored = hash.hex();
    return out;
  }

  /// The packing's version of a file of raw video, as its blocks of images have it: by its first record's (`packed.hpp`). 0 where no whole
  /// header begins it, and its bytes are packed as they were.
  static std::uint16_t packed_version(int original) {
    std::array<std::byte, kImageHeaderLeast> start{};
    const ssize_t got = pread(original, start.data(), start.size(), 0);
    if (got != static_cast<ssize_t>(start.size())) return kPackedVersion;
    return image_header_bytes(start) == kImageHeaderBytesV1 || image_header_bytes(start) == 0 ? kPackedVersion : kPackedVersionDeep;
  }

  void copy(Recording& r, const File& file) {
    const int here = file.video ? r.here_video.get() : r.here.get(), there = file.video ? r.there_video.get() : r.there.get();
    const std::string called = r.called(file.video ? "video/" + file.name : file.name), stored_as = file.stored_as();
    const Descriptor original(file_in(here, file.name));
    if (!original) throw Stays{errno == ELOOP || errno == EMLINK ? "it is a link, and those are not followed" : "it cannot be opened: " + in_words(errno)};
    struct stat is;
    if (fstat(original.get(), &is) != 0 || !S_ISREG(is.st_mode)) throw Stays{"it is no file"};
    // A change in the same moment as the last one would leave its time as it is. Let that moment pass.
    if (lab_now() - Identity(is).changed_ns < 20'000'000) std::this_thread::sleep_for(20ms);
    const Identity was = identity(original.get());
    if (file.said && static_cast<std::uint64_t>(was.size) != file.said->bytes) {
      throw Stays{"it is " + std::to_string(was.size) + " bytes here, not the " + std::to_string(file.said->bytes) + " that were recorded"};
    }

    Sum sum;
    std::string blake3;
    std::optional<Identity> copy = copy_there(original.get(), file, there, stored_as, called, sum, blake3);
    if (!copy) copy = new_copy(original.get(), file, there, stored_as, sum, blake3);
    if (!file.said) {
      // Nobody took its sum while it was recorded. So the copy is held to a second reading of the original.
      forget_cached(original.get());
      if (sum_here(original.get()) != sum) throw Stays{"read twice, it was not the same"};
    }
    if (file.video) {
      Json about = file.about;
      about["bytes"] = sum.bytes, about["crc32"] = crc_text(sum.crc32);
      if (!file.said) about["sum_taken"] = "when it was copied";
      about["packed"] = {{"file", stored_as}, {"bytes", copy->size}, {"blake3", blake3}, {"form", "xeyes-packed-video"}, {"version", packed_version(original.get())},
                         {"checked_lab_ns", lab_now()}, {"program", program()}};
      still_known(description_not_known(small_in(there, file.description()), "on the lab's storage, " + r.called("video/" + file.description())));
      put(there, file.description(), about);
    } else {
      r.stored["copied"][file.name] = {{"bytes", sum.bytes}, {"crc32", crc_text(sum.crc32)}, {"blake3", blake3},
                                       {"sum_taken", file.said ? "while it was recorded" : "when it was copied"}};
      put(there, "storage.json", r.stored);
    }

    lab_.still_there();
    std::vector<std::string> path = r.path;
    if (file.video) path.emplace_back("video");
    path.push_back(stored_as);
    if (const auto now = lab_.seen_anew(path); !now || !now->same_file(*copy) || now->size != copy->size) {
      throw Over{"the copy that was checked is not where it was put on the lab's storage"};
    }
    ++counts_.checked;
    counts_.bytes += sum.bytes, counts_.stored_bytes += static_cast<std::uint64_t>(copy->size);
    note(r, {{"event", "checked"}, {"file", file.video ? "video/" + file.name : file.name}, {"bytes", sum.bytes}, {"stored_bytes", copy->size}});
    if (options_.keep) return say(called + ": copied and checked. It stays here too, as asked");

    go_on(true);
    const auto now = look(here, file.name);
    if (!now || !(Identity(*now) == was)) throw Stays{"it has changed since it was read"};
    if (unlinkat(here, file.name.c_str(), 0) != 0) throw Stays{"it cannot be removed: " + in_words(errno)};
    ++counts_.removed;
    fsync(here);
    say(called + ": copied, checked, and removed here");
  }

  Sum sum_here(int original) {
    if (lseek(original, 0, SEEK_SET) != 0) throw Stays{"it cannot be read: " + in_words(errno)};
    try {
      return plain_sum(original, [this] { go_on(); });
    } catch (const PackError& e) {
      throw Stays{std::string("it ") + e.what()};
    }
  }

  /// A copy that an earlier run left there, if it is a good one. **It is checked again**: who knows how that run ended.
  std::optional<Identity> copy_there(int original, const File& file, int there, const std::string& stored_as, const std::string& called, Sum& sum,
                                     std::string& blake3) {
    if (!look(there, stored_as)) return std::nullopt;
    const Descriptor copy(file_in(there, stored_as));
    if (!copy || !S_ISREG(look(there, stored_as).value_or(empty_stat()).st_mode)) throw Stays{"what has its place on the lab's storage is no file"};
    sum = file.said ? *file.said : sum_here(original);
    const std::int64_t start = real_clock().now();
    try {
      sync(copy.get());
      const bool good = read_back(copy.get(), file.video, blake3) == sum;
      counts_.checking_ns += real_clock().now() - start;
      if (good) return identity(copy.get());
    } catch (const PackError& e) {
      if (e.error != 0) throw Over{"the copy on the lab's storage " + std::string(e.what())};
    }
    say(called + ": the copy that is there is not what was recorded. A new one is made");
    return std::nullopt;
  }
  static struct stat empty_stat() {
    struct stat out {};
    return out;
  }

  Identity new_copy(int original, const File& file, int there, const std::string& stored_as, Sum& sum, std::string& blake3) {
    const std::int64_t start = real_clock().now();
    Part part{there, unfinished(stored_as)};
    const Descriptor writing(openat(there, part.name.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0644));
    if (!writing) lab_failed(errno);
    const auto give = [&](std::span<const std::byte> bytes) { write_all(writing.get(), bytes); };
    const auto between = [&] { go_on(); };
    if (lseek(original, 0, SEEK_SET) != 0) throw Stays{"it cannot be read: " + in_words(errno)};
    try {
      sum = file.video ? pack(original, threads_, give, between) : copy_plain(original, give, between);
    } catch (const PackError& e) {
      throw Stays{std::string("it ") + e.what()};
    }
    if (file.said && sum != *file.said) throw Stays{"it is damaged here: its bytes are not those that were recorded"};
    sync(writing.get());
    const std::int64_t written = real_clock().now();
    counts_.copying_ns += written - start;

    const Descriptor copy(file_in(there, part.name));
    if (!copy || !identity(copy.get()).same_file(identity(writing.get()))) throw Over{"the copy is not where it was written on the lab's storage"};
    std::optional<Sum> back;
    std::string why = "its bytes are not those that were recorded";
    try {
      back = read_back(copy.get(), file.video, blake3);
    } catch (const PackError& e) {
      if (e.error != 0) throw Over{"the copy on the lab's storage " + std::string(e.what())};
      why = e.what();
    }
    counts_.checking_ns += real_clock().now() - written;
    if (back != sum) throw Stays{"its copy is damaged on the lab's storage (" + why + "), and was thrown away. Run this again"};
    if (renameat(there, part.name.c_str(), there, stored_as.c_str()) != 0) lab_failed(errno);
    part.name.clear();
    return identity(copy.get());
  }

  static Sum copy_plain(int from, const std::function<void(std::span<const std::byte>)>& give, const std::function<void()>& between) {
    Sum sum;
    Crc32 crc;
    std::vector<std::byte> bytes(8 << 20);
    while (const std::size_t got = read_from(from, bytes)) {
      const auto some = std::span<const std::byte>(bytes).first(got);
      crc.add(some), sum.bytes += got;
      give(some);
      between();
    }
    sum.crc32 = crc.value();
    return sum;
  }

  const CopyOptions options_;
  const int threads_;
  const fs::path from_;
  const Lab lab_;
  Descriptor folder_;
  std::vector<std::unique_ptr<Recording>> recordings_;
  Recording* log_to_ = nullptr;
  std::int64_t asked_ns_ = 0;
  CopyCounts counts_;
};

}  // namespace

namespace {

bool is_video(const std::string& name) { return (name.starts_with("left-") || name.starts_with("right-")) && ends(name, ".ximg"); }

/// Of one recording.
std::uint64_t waiting_in(int recording, const std::function<void()>& between) {
  std::set<std::string> checked;
  if (const Descriptor log(file_in(recording, kLog)); log) {
    std::string text;
    std::vector<std::byte> some(1 << 16);
    while (const std::size_t got = read_from(log.get(), some)) text.append(reinterpret_cast<const char*>(some.data()), got);
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
      const Json one = Json::parse(line, nullptr, false);
      if (one.is_object() && text_of(one, "event") == "checked") checked.insert(text_of(one, "file"));
    }
  }
  std::uint64_t count = 0;
  const auto waits = [&](int folder, const std::string& name, const std::string& called) {
    between();
    const auto is = look(folder, name);
    count += is && S_ISREG(is->st_mode) && !checked.contains(called);
  };
  waits(recording, "patches.bin", "patches.bin");
  const Descriptor video(folder_in(recording, "video"));
  if (!video) return count;
  for (const std::string& name : names(video.get())) {
    if (is_video(name)) waits(video.get(), name, "video/" + name);
  }
  return count;
}

std::uint64_t waiting_under(int folder, const fs::path& path, const fs::path& recorded, int deeper, const std::function<void()>& between) {
  between();
  if (path == recorded) return 0;
  try {
    if (look(folder, "storage.json")) return waiting_in(folder, between);
    if (deeper == 0 || look(folder, kMark)) return 0;  // in the lab's storage nothing waits
    std::uint64_t count = 0;
    for (const std::string& name : names(folder)) {
      const Descriptor inside(folder_in(folder, name));
      if (inside) count += waiting_under(inside.get(), path / name, recorded, deeper - 1, between);
    }
    return count;
  } catch (const Over&) {
    return 0;  // it went while it was looked at
  } catch (const PackError&) {
    return 0;
  }
}

}  // namespace

std::uint64_t waiting_to_be_copied(const std::string& root, const std::string& recorded, const std::function<void()>& between) {
  constexpr int kDeepest = 8;
  const Descriptor folder(::open(root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  return folder ? waiting_under(folder.get(), "", recorded.empty() ? "." : fs::path(recorded + "/").lexically_normal().parent_path(), kDeepest, between) : 0;
}

CopyCounts copy_recordings(const CopyOptions& options) {
  try {
    return Copying(options).run();
  } catch (const Over& over) {
    throw CopyError(over.why);
  } catch (const RecordError& e) {
    throw CopyError(e.what());
  }
}

namespace {

/// One JSON file in a session's `xeyes/` folder, beside its recordings: whole or not at all, and on the drive before this returns. `said`
/// is given the highest-numbered recording's folder there as it is written. Empty if it was written; otherwise why not.
std::string write_beside(const std::string& folder, const std::string& name, const std::function<Json(std::uint32_t)>& said) noexcept {
  std::string part;
  int session = -1;
  try {
    const Descriptor opened(::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!opened) return folder + ": " + in_words(errno);
    session = opened.get();
    std::uint32_t after = 0;  // every recording that has begun, and any whose folder is made: none can be begun after this
    for (const std::string& one : names(session)) {
      if (number(one) && one.size() <= 9) after = std::max(after, static_cast<std::uint32_t>(std::stoul(one)));
    }
    const std::string text = said(after).dump(1, ' ', false, Json::error_handler_t::replace) + "\n";
    part = unfinished(name);
    const Descriptor file(openat(session, part.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0644));
    std::string why;
    if (!file) why = in_words(errno);
    else if (const int error = write_to(file.get(), std::as_bytes(std::span(text))).second) why = in_words(error);
    else if (fsync(file.get()) != 0) why = in_words(errno);
    else if (renameat(session, part.c_str(), session, name.c_str()) != 0) why = in_words(errno);
    else part.clear();
    if (why.empty() && fsync(session) != 0 && errno != EINVAL && errno != ENOTSUP) why = in_words(errno);
    if (!part.empty()) unlinkat(session, part.c_str(), 0);
    return why.empty() ? why : name + " cannot be written in " + folder + ": " + why;
  } catch (const Over& over) {
    return folder + ": " + over.why;
  } catch (const std::exception& e) {
    return folder + ": " + e.what();
  }
}

}  // namespace

std::string write_session_over(const std::string& folder, const std::string& who, const std::string& by) noexcept {
  return write_beside(folder, kSessionOver, [&](std::uint32_t after) {
    return Json{{"format", "xeyes-session-over"}, {"version", 1}, {"event", "session_over"}, {"who", who}, {"after", after}, {"lab_ns", lab_now()}, {"by", by}};
  });
}

std::string write_unrecorded_warn(const std::string& folder, const std::string& change_json) noexcept {
  try {
    const Json change = Json::parse(change_json);
    const std::int64_t now = lab_now();
    return write_beside(folder, std::string(kUnrecordedWarn) + "." + std::to_string(now) + ".json", [&](std::uint32_t after) {
      Json said{{"format", "xeyes-lamp-dim-band"}, {"version", 1}, {"event", "lamp_dim_band"}, {"after", after}, {"lab_ns", now}};
      for (const char* const key : {"value", "who", "asks", "first_lab_ns", "last_lab_ns"}) said[key] = change.value(key, Json());
      return said;
    });
  } catch (const std::exception& e) {
    return folder + ": " + e.what();
  }
}

void mark_lab_storage(const std::string& folder) {
  const Descriptor there(::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (!there) throw CopyError(folder + ": " + in_words(errno));
  if (json_in(there.get(), kMark)) throw CopyError(folder + ": there is a " + kMark + " already");
  const Json mark{{"format", "xeyes-lab-storage"}, {"version", 1}, {"id", some_hex() + some_hex()},
                  {"means", "xeyes-copy may put recordings here, and then remove them from the recording PC"}};
  if (const int error = write_json(fs::path(folder) / kMark, mark)) throw CopyError(folder + ": " + reason(error));
}

}  // namespace xgaze
