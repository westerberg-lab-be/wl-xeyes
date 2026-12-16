#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "xeyes/camera.hpp"
#include "xeyes/finder.hpp"
#include "xeyes/space.hpp"
#include "xeyes/validity.hpp"

namespace xeyes {

/// What `xeyes-track --settings FILE` reads: TOML, with a table for each eye and what both share above them.
///
///     setup = 2                  # the arrangement of cameras and lamp; left out, not stated
///     number = 14                # of these settings; left out, not stated
///     camera = "example.toml"    # the camera's numbers, beside this file. No default
///     barcode_bit = 0            # how the cameras read the barcode line; left out, the files say "not known"
///     barcode_inverted = false
///     barcode_read_at_ns = 0     # when in the exposure, from its start, and how far that may be off: both, or neither
///     barcode_read_at_error_ns = 1000
///     space_warn_hours = 1       # when to say that the drive fills, and what to give up then: `SpaceLimits`, and so the others
///     lab_clock_every_s = 60     # how often the recording says how this PC's calendar clock stands
///     lamp_dim_part = 0.7        # with P1 less bright than this part of what it was, the lamp is taken to be dim, and that is said
///     lamp_dim_band = 0.05       # and it is held until P1 is back above that by this much, 0 to 0.2; the console's `warn` changes it
///     p4_edge_mm = 0.15          # any field of `Settings` and `Limits`, under its own name
///     barcode_protocol = "wl-sync's barcode frame, version 1"   # what the line carries; left out, not stated
///     temperature_every_s = 60   # how often the recording says how warm each camera and this PC are
///     condensed_every_ms = 100   # condensed video keeps one image of each eye this often, 0 none: `Setup::Condensed`
///     condensed_audit_s = 2      # and a stretch this long of every image,
///     condensed_audit_every_s = 60   # once in this long of the lab's clock, 0 none
///     [left]
///     p4_model = [0.467, -0.618, 0.0, 0.105, 0.0, -0.618]   # an eye's own word goes before the shared one
///     [left.optics]              # what a person set up and no program can read: `kOpticsFacts`
///     lens = "…"
///     f_number = 8
///     [lamp]                     # likewise: `kLampFacts`
///     cap_ma = 1000
///
/// `optics` and `lamp` are written into every recording as they are, and together name the optical setup (`optical_setup`).
using Fact = std::variant<std::string, double, bool>;
using Facts = std::map<std::string, Fact, std::less<>>;
/// A person's word, of one kind, under a name the file must spell so.
struct FactName {
  std::string_view name;
  enum class Kind : std::uint8_t { text, number, yes_no } kind;
  std::string_view means;
};
inline constexpr std::array kOpticsFacts{
    FactName{"camera", FactName::Kind::text, "the camera mounted for this eye, by its serial number"},
    FactName{"lens", FactName::Kind::text, "the lens, maker and model"},
    FactName{"focal_mm", FactName::Kind::number, "its focal length, mm"},
    FactName{"f_number", FactName::Kind::number, "its aperture, set by hand"},
    FactName{"rings", FactName::Kind::text, "spacers or extension rings between lens and camera"},
    FactName{"filter", FactName::Kind::text, "the filter in front of the lens"},
    FactName{"um_per_px", FactName::Kind::number, "um at the eye per pixel, as measured on this setup"},
    FactName{"um_per_px_measured", FactName::Kind::text, "when and how that was measured, and where it is recorded"},
    FactName{"camera_below_deg", FactName::Kind::number, "the camera's angle below straight ahead, as installed"},
    FactName{"camera_side_deg", FactName::Kind::number, "its angle to the side, toward the animal's own left positive"},
    FactName{"camera_distance_mm", FactName::Kind::number, "from the cornea to the lens's front"},
    FactName{"mirrored", FactName::Kind::yes_no, "whether a mirror lies between the eye and the camera"},
};
inline constexpr std::array kLampFacts{
    FactName{"led", FactName::Kind::text, "the LED, maker and model"},
    FactName{"diffuser", FactName::Kind::text, "what spreads its light, if anything"},
    FactName{"nd_od", FactName::Kind::number, "the fixed neutral-density filter's optical density"},
    FactName{"cap_ma", FactName::Kind::number, "the sealed current limits, mA"},
    FactName{"meter_w_m2", FactName::Kind::number, "the last reading of the meter at the eye, W/m2, at the cap"},
    FactName{"meter_read", FactName::Kind::text, "when, with which meter, and where it is recorded"},
    FactName{"below_deg", FactName::Kind::number, "the lamp's angle below straight ahead"},
    FactName{"side_deg", FactName::Kind::number, "its angle to the side, toward the animal's own left positive"},
    FactName{"distance_mm", FactName::Kind::number, "from the eyes' middle to the lamp's face"},
};

struct Setup {
  struct OneEye {
    CameraFacts camera;
    Settings find;
    Limits judge;
    std::optional<Facts> optics = std::nullopt;  ///< nothing: the file has no `[left.optics]`
  };
  /// How the cameras read the sync box's line, for whoever reads the files. Nothing here uses it.
  struct BarcodeLine {
    std::optional<std::int64_t> line_bit;  ///< which of the camera's input bits it is
    std::optional<bool> inverted;          ///< whether that bit is 1 while the line is low
    struct At {
      std::int64_t ns = 0, error_ns = 0;
    };
    std::optional<At> read_at;             ///< when it is read, from the start of the exposure
    std::optional<std::string> protocol;   ///< what it carries, and which version of it
  };
  /// What condensed video keeps besides its first and last part and what lies near a loss (PI 2026-12-13, G6): so that a
  /// reader can see what the eye looked like while all went well. Neither is chosen by anything the tracker sees.
  struct Condensed {
    double every_ms = 100;       ///< one image of each eye, each at the same pulse, this often; 0 none
    double audit_s = 2;          ///< a stretch of every image, the same pulses for both eyes,
    double audit_every_s = 60;   ///< at the first sample in each so long of the lab's clock that lies in its first `audit_s`; 0 none
    bool operator==(const Condensed&) const = default;
  };
  std::uint16_t setup = 0;
  std::uint32_t number = 0;
  BarcodeLine barcode;
  SpaceLimits space;
  Condensed condensed;
  double lab_clock_every_s = 60;
  double temperature_every_s = 60;
  double lamp_dim_part = 0.7;
  /// Welfare item 2, the lamp's warning only (XY-072, `src/lamp_dim.hpp`): once the lamp is said to be dim, it is said until P1 is back at
  /// `lamp_dim_part` plus this, so that a reading that hovers at the threshold does not turn the warning on and off. It changes nothing of
  /// the lamp. **0.05 is an engineering default, unmeasured, set on simulated eyes**, which look still and keep P1 steady and so could not
  /// set it; it is re-set with a real lamp (XY-031). Why 0.05: a sixth of the 0.3 drop that 0.7 calls dim, so a lamp that comes back ends
  /// the warning as before, and only a reading that stays between 70% and 75% of the usual keeps it. Where the warning begins is unchanged.
  double lamp_dim_band = 0.05;
  /// What the file asked for and was given otherwise, in words: the console shows each, and each recording has it (`not_taken_up`).
  /// Today only a `lamp_dim_band` that would keep the lamp's warning with P1 as bright as usual, narrowed to `1 - lamp_dim_part`.
  std::vector<std::string> notes;
  std::array<OneEye, 2> eyes;  ///< left, right
  std::optional<Facts> lamp = std::nullopt;  ///< nothing: the file has no `[lamp]`
};

/// Throws `CameraError`, naming the file and the value, for one that is missing, unknown, mistyped or not a
/// setting's own kind. Whether the finder can use a number is for the finder to say.
Setup load_setup(const std::string& path);

}  // namespace xeyes
