#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>

/// A recording read again after it ended, with the session's own settings or with better ones.
/// `docs/contracts/improved.md` is what it leaves; `src/record_again.cpp` says how it reads.
namespace xeyes {

struct RetrackOptions {
  std::string session;   ///< the folder with the recording's `live.json`
  std::string storage;   ///< the folder with its `storage.json`: on this PC, or its copy on the lab's storage
  std::string settings;  ///< a settings file; empty, the settings the recording was made with, each change where it was made
  /// What is worth a line for whoever started it.
  std::function<void(const std::string&)> say;
};

struct RetrackCounts {
  struct OneEye {
    std::uint64_t came = 0;     ///< images that came, live
    std::uint64_t video = 0;    ///< read again from the video
    std::uint64_t patches = 0;  ///< read again from the patches
    std::uint64_t nothing = 0;  ///< neither was kept
    std::uint64_t no_row = 0;   ///< images of the video that belong to no row, and were not used
  };
  std::uint32_t number = 0;
  std::string folder;  ///< `improved/<number>` in the storage folder
  std::uint64_t rows = 0;
  std::array<OneEye, 2> eyes;
};

/// Reads the recording again into the next free `improved/<n>/`. **It opens everything else for reading only**, and the folder has its
/// name only once it is whole. Throws `RecordError`, or `CameraError` for a settings file.
RetrackCounts read_again(const RetrackOptions& options);

}  // namespace xeyes
