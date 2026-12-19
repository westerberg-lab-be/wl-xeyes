#pragma once

#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>

/// After a session: each video file made smaller without loss, copied to the lab's storage, read back from there and
/// compared with the sum that was taken while it was recorded, **and only then removed here**. `xeyes-copy` is this
/// with a command line; `docs/contracts/xeyes-files.md` says what it leaves in both places.
///
/// **At every moment there is the original, whole, or a copy that was checked**, however this program ends and whatever
/// becomes of the lab's storage. What is in doubt stays, and it is said.
namespace xeyes {

/// What keeps the copying from starting at all, in words.
struct CopyError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

struct CopyOptions {
  std::string from;  ///< one recording's storage folder, or a folder with numbered recordings in it: 1, 2, ...
  std::string to;    ///< what becomes its place on the lab's storage. Made if it is not there
  bool keep = false;  ///< copy and check, and remove nothing
  int threads = 0;    ///< that pack and unpack; 0: half of what this PC has, 8 at most
  /// The session's `xeyes/` folder on this PC, whose recordings these are: then `DONE` is written there once the session is over and
  /// every recording of it is whole on the lab's storage (`docs/contracts/xeyes-files.md`, "DONE"). Empty: no DONE.
  std::string session = {};
  std::function<void(const std::string&)> say = nullptr;  ///< a line for a person
};

struct CopyCounts {
  std::uint64_t checked = 0;       ///< files whose copy was read back and is what was recorded
  std::uint64_t removed = 0;       ///< of those, originals that are gone now
  std::uint64_t kept = 0;          ///< files that should have gone and did not, each with its reason said
  std::uint64_t bytes = 0;         ///< of the checked files, as recorded
  std::uint64_t stored_bytes = 0;  ///< as they lie on the lab's storage
  std::int64_t copying_ns = 0;     ///< reading, packing, writing
  std::int64_t checking_ns = 0;    ///< reading back, unpacking, comparing
  std::string stopped = {};        ///< why it ended early, if it did
  bool done = false;               ///< `DONE` was written by this run
  std::string not_done = {};       ///< why it was not, with a session given; empty if it was, or was there already
};

/// Throws `CopyError` if it cannot begin: the lab's storage is not there or is not marked as such, a session is being recorded on this
/// drive, another copy is running, there is nothing that was recorded. Nothing has been changed then.
CopyCounts copy_recordings(const CopyOptions& options);

/// How many files under this storage root a copy would still take: video and patches of every recording there, however deep, but for
/// those whose copy is known to be good (`--keep` leaves them here). Not of the recording in `recorded`, a folder under the root: it
/// is being made. Follows no link, changes nothing and takes no lock, so it can be asked while a copy runs. `between` is called now
/// and then; what it throws ends this.
std::uint64_t waiting_to_be_copied(const std::string& root, const std::string& recorded, const std::function<void()>& between);

/// **wl-xcon's word that a session is over, where no recording takes it**: `session_over.json` in the session's `xeyes/` folder, `folder`
/// (`docs/contracts/xeyes-files.md`). For `close` with `over` while nothing records the session: after a restart that has not recorded it
/// again, while no tracker runs (`xeyes-track --session-over`, which `xeyes-run` starts), or when the recorder had no room for the line.
/// The copy takes it as it takes a `session_over` line, for the recordings up to `after`: the highest-numbered folder in `folder` as it is
/// written. Whole or not at all, and on the drive before this returns. Empty if it was written; otherwise why not.
std::string write_session_over(const std::string& folder, const std::string& who, const std::string& by) noexcept;

/// **A change of the lamp warning's band that no recording took** (XY-072, welfare item 2's warning): the last `warn` sent while a session
/// was not recorded since a restart, when it is closed before it is recorded again, or when the recording it goes on in has no room for it.
/// `lamp_dim_band.<lab_ns>.json` in the session's `xeyes/` folder, as `session_over.json` is written; `change_json` is the JSON object
/// `{value, who, asks, first_lab_ns, last_lab_ns}`: the last band asked, by whom, and how many asks it stands for between those times.
/// A killed run's unfinished one is taken away by `xeyes-copy` before DONE, as `session_over.json`'s is. Empty if it was written; otherwise
/// why not.
std::string write_unrecorded_warn(const std::string& folder, const std::string& change_json) noexcept;

/// Says, once and by a person, that this folder is the lab's storage: writes `xeyes-lab-storage.json` there. **A drive that is
/// not mounted is an empty folder with the right name**, and a copy into it would stay on this PC. Throws `CopyError`.
void mark_lab_storage(const std::string& folder);

}  // namespace xeyes
