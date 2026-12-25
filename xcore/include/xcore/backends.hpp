#pragma once

#include <memory>
#include <span>
#include <string>
#include <string_view>

#include "xcore/camera.hpp"

/// The way in for camera back ends that live outside this repository: a build is told of them by name (`WL_CAMERA_BACKENDS`), and a
/// program asks for a camera by that name and a serial number. `docs/xcore.md` says how to write one and how to build one in.
namespace xcore {

/// The number of this interface: `BackEndAsked`, `Camera`, and what is promised here. It goes up when a back end written before would
/// be wrong now, though it might still compile. A macro, so that the refusal of another number can say this one.
#define WL_CAMERA_INTERFACE 1
inline constexpr int kBackEndInterface = WL_CAMERA_INTERFACE;

/// What a back end is given for one camera, by the number of the interface it was written for. Only this interface's is there.
template <int Interface>
struct BackEndAsked;
template <>
struct BackEndAsked<kBackEndInterface> {
  CameraFacts facts;     ///< the camera's public file, as read
  std::string serial;    ///< which camera; never empty
  std::string settings;  ///< the path of the back end's own settings file, as the person gave it. Empty: none, and whether that will do is the back end's to say
  Clock& clock;          ///< what the program waits on; it outlives the camera
};

/// **One function, one camera.** It makes the camera and does not open it: opening, setting and failing are `Camera`'s. For settings it cannot use
/// it throws `CameraError`, naming the file and the key, here or in `open`. Anything else thrown here, in `do_open` or in `do_arm` is made one.
/// - **The order in which cameras are made and opened does not matter**, and a program may make a second object of a camera before it lets
///   the first go, but opens it only after. **The back end refuses the second of two opened at once**, with `CameraError`.
/// - **It takes exactly one spelling of a serial number**, and refuses every other ("017" for "17", small letters for large): the program keeps two
///   trackers, and two eyes, from one camera by comparing the serial as it is written.
/// - **One thread per camera:** each is used by one thread at a time, and two cameras by two threads at once. (`heat` is asked from any.)
/// - **What two cameras share (a card, a maker's library), the back end keeps inside itself**, locks and all. Losing one camera leaves the other
///   running; losing what they share is `Lost` for each.
using MakesCamera = std::unique_ptr<Camera> (*)(const BackEndAsked<kBackEndInterface>& asked);

/// One back end of this build.
struct BackEnd {
  std::string_view name;
  std::string_view version;  ///< its folder's git commit at this build, "-dirty" after it if files had changed; or "not a checkout"
  MakesCamera make;

  /// The camera, not opened yet. Throws `CameraError`, **and nothing else, whatever the back end throws**; also where it gives none.
  std::unique_ptr<Camera> camera(const BackEndAsked<kBackEndInterface>& asked) const;
};

/// Those of this build, in the order CMake was given them. The build writes this table: link `xcore::backends`.
std::span<const BackEnd> back_ends() noexcept;

/// The one of that name. Throws `std::invalid_argument`, "NAME: not in this build", with what is there. **There is nothing to fall back to, and
/// never a simulated camera.** Not a `CameraError`: such a camera is not one that could not be opened.
const BackEnd& back_end_named(std::string_view name, std::span<const BackEnd> among = back_ends());

}  // namespace xcore

#define WL_CAMERA_TEXT_OF(number) #number
#define WL_CAMERA_TEXT(number) WL_CAMERA_TEXT_OF(number)

/// Begins a back end's one function, and states the interface it was **written for**, as a plain number:
///
///     WL_CAMERA_BACK_END(dummy, 1, asked) { return std::make_unique<Dummy>(asked.facts, asked.serial); }
///
/// Written for another number, it does not compile. **There is no other way to write one:** a function written without this has its number checked
/// by nobody.
#define WL_CAMERA_BACK_END(name, written_for, asked)                                                                             \
  static_assert(#written_for[0] >= '0' && #written_for[0] <= '9', "camera back end " #name ": say the interface it was written " \
                "for as a plain number, not " #written_for);                                                                     \
  static_assert((written_for) == ::xcore::kBackEndInterface, "camera back end " #name " was written for interface " #written_for \
                ", and this is interface " WL_CAMERA_TEXT(WL_CAMERA_INTERFACE));                                                 \
  std::unique_ptr<::xcore::Camera> wl_camera_##name(const ::xcore::BackEndAsked<written_for>& asked)
