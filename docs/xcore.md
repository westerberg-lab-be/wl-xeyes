# `xcore`, the layer shared with wl-xspectator

`xcore/` holds what wl-xgaze and the behavior cameras (wl-xspectator) both need: cameras, clocks, the room on a drive, the rules of a
restart, and the console's link. It is a CMake project of its own, `wl_xcore`, whose names are in `xcore::`. It knows nothing of the tracker.

- **It lives here and is changed here**, under this repository's review and its clean room (`CLEANROOM.md`), whoever needs the change.
  wl-xspectator uses a commit of `main`, never a copy.
- **It came out of the tracker unchanged but for names.** Branch point: `dc424553b7c4c43f9dbb4aa4efaf313c133c271e`.
  `python tools/xcore_moved.py dc424553b7c4c43f9dbb4aa4efaf313c133c271e --at dc8ec4c31c03049536c0e7a00c47e9c000b7f3e0` compares every file, as the
  commit that moved them left it, with what it was, and prints the few lines that differ. `tests/test_xcore.py` runs that check; in a checkout without history it is skipped, but for the full check.
  **Moved files have been changed since** (first `camera.hpp` and `camera.cpp`, 2026-12-25: only a `CameraError` leaves a camera), so `MOVED_AT` in
  that test is the commit that moved them, and it goes on checking the move.
- **Every old path still works.** `include/xgaze/camera.hpp`, `src/path.hpp` and the others lead to the new headers, and `xgaze::` has every name.
- Its version is wl-xgaze's own; the test holds the two together.

**Welfare item 1.** The rules of the restart are now `xcore/include/xcore/restarter.hpp` and `xcore/src/restarter.cpp`, moved unchanged (the
PI, 2026-12-19). `src/xgaze_run.cpp`, which uses them, was not touched. The review is still the PI's, and still to come, before any animal.

## Using it
```cmake
add_subdirectory(xcore)  # or FetchContent with SOURCE_SUBDIR xcore
target_link_libraries(mine PRIVATE xcore::xcore)
```
`xcore::toml`, `xcore::json` and `xcore::cppzmq` carry the headers of toml++, nlohmann/json and cppzmq (with libzmq, a shared library).
Link the one that a header below names. It needs CMake 3.28 and C++20.

## What is in it
Under `xcore/include/xcore/`:

| Header | Names |
|---|---|
| `camera.hpp` | An image's record: `Eye`, `PixelFormat`, `pixel_format_named`, `name_of`, `fits`, `pixel_bytes`, `ImageHeader`, `pack`, `image_header_bytes`, `unpack_image_header`, `pixel_value`, `to_eight`, `lay_out`, `kImageVersion`, `kImageHeaderBytes`, `kImageHeaderBytesV1`, `kImageHeaderLeast`, `kTriggersUnknown`, `kGainUnknown`, `kNoCameraTimeFrom`, `kCameraTimeUnknown`, `knows_time` |
| | A camera's numbers: `ImageDelay`, `CameraFacts`, `CameraReport`, `CameraHeat`, `simulated_report`, `simulated_heat`, `CameraError`, `load_camera` |
| | Time: `Clock`, `real_clock`, `SteppedClock` |
| | The interface: `Camera`, `Image`, `Waited`, `Broken`, `Lost`, `Ended`, `Next` (one of those five), `Answers` (to visit it with) |
| | The back ends: `Faults` (with `broken_every`), `SimCamera`, `FileCamera`, `PushCamera`; and `Descriptor` |
| `clock.hpp` | `TimeMessage`, `pack`, `unpack_time`, `RigTime`, `TimeMap`, `ClockPair`, `TimeExchange`, `TimeAsker`, `NewestMap`, `RigClock`, `middle_of`, `CameraClock`, `Onward`, `kNoError`, `kNoClock` |
| `lab_clock.hpp` | `LabTime`, `LabClock`, `lab_time`, `LabClockState`, `lab_clock_state` |
| `space.hpp` | `Keep`, `SpaceLimits`, `SpaceState`, `Space`, `room_in` |
| `restarter.hpp` | `Restarter` (**welfare item 1**) |
| `control_socket.hpp` | `ConsoleSocket`. Needs `xcore::cppzmq` |
| `control_asked.hpp` | `Json`, `No`, `Asked`, `answer_to_nobody`, `request_in`, `packed`, `in_quotes`, `valid_utf8`, `short_`. Needs `xcore::json` |
| `control_shape.hpp` | `one_msgpack_value`, `kLongestRequest`, `kDeepest` |
| `only_camera_errors.hpp` | `only_camera_errors`, `words_of_what_was_thrown`. New |
| `path.hpp` | `Wake`, `Queue`, `Copy`, `Newest` |
| `bytes.hpp` | `ByteWriter`, `ByteReader` |
| `udp.hpp` | `connected_udp` |
| `toml_file.hpp` | `parsed_toml`. Needs `xcore::toml` |
| `backends.hpp` | `BackEndAsked`, `MakesCamera`, `BackEnd`, `back_ends`, `back_end_named`, `kBackEndInterface`, and the macro `WL_CAMERA_BACK_END`. Needs `xcore::backends`. New: [below](#camera-back-ends-from-elsewhere) |
| `barcode.hpp` | `Barcode`, `kErrorUnknown`. New: they were in `include/xgaze/live.hpp`, which now takes them from here |
| `version.hpp` | `version`. New |

**Not in it, though near:** `kAnswerWithinS`, which is `xgaze-run`'s and stays in `src/control_shape.hpp`; `src/trigger_match.hpp`; what a
restart keeps (`src/kept.hpp`); the pictures, the commands, the sender, the recorder and the copy.

## Camera back ends from elsewhere
A back end that cannot be in this public repository is **built in by name**. Without one, everything builds, tests and runs on the cameras that need no
hardware, as always.

### Building one in
```
cmake -S . -B build -DWL_CAMERA_BACKENDS="NAME=FOLDER;NAME=FOLDER"
```
- A name is a small letter, and then small letters, digits and `_`; not `sim`, `file` or `push`. A relative folder is from the top `CMakeLists.txt`.
- CMake refuses, naming the entry: one that is not `NAME=FOLDER`, a bad name, a name twice, a folder that is not there or has no `CMakeLists.txt`, one that makes no
  static library `wl_camera_NAME`, and a library of that name that something else made. `none` is no name either.
- **Static, always.** A shared library of a maker's is linked to the static one, `PRIVATE`, and the program then finds it as any other; that is tested.
- **The build writes the table of names itself** (`wl_camera_table.cpp`), with each function in it, so the linker cannot drop one unseen.
- **Each one's commit is found at every build**: `git rev-parse HEAD` of its folder, with `-dirty` if anything in that checkout had changed
  or was new; "not a checkout" where git does not hold the folder. There is nothing to configure again after an edit or a commit there: build.
- A program of your own links `xcore::backends` beside `xcore::xcore`, finds one with `back_end_named(name)` and makes the camera with its `camera({facts, serial, settings, clock})`.

`xgaze-track --left NAME:SERIAL --left-back-end FILE` then takes that camera; `--right` likewise. **A name that is not in the build refuses to start**, "NAME: not in this
build", with the names that are; it is never simulated. So does the same `NAME:SERIAL` for both eyes. A camera that is in the build and cannot be opened is treated as any other camera that cannot.

### Writing one
The folder's `CMakeLists.txt` makes one library, and the library has one function of the same name:
```cmake
add_library(wl_camera_dummy STATIC dummy.cpp)
target_link_libraries(wl_camera_dummy PRIVATE xcore::xcore xcore::toml)
```
```cpp
WL_CAMERA_BACK_END(dummy, 1, asked) {  // 1: the interface it was written for
  return std::make_unique<Dummy>(asked.facts, asked.serial, read(asked.settings), asked.clock);
}
```
**The macro is required.** It alone checks the number; a function written by hand is checked by nobody.

`tests/backends/dummy/` is a whole one, to start from. What it is given, and what it must keep to:
- **`facts`**, the camera's public file, which holds numbers only and stays strict; **`serial`**; **`settings`**, the path of a file of its own for everything else
  the camera needs, as the person gave it, or empty; and **`clock`**. It refuses an unknown or a missing key by name. Whether it can do without the file is its own to say.
- **It makes the camera and does not open it.** Opening, setting and failing are `Camera`'s (`camera.hpp`). It throws `CameraError` for what it cannot use.
- **Only a `CameraError` leaves a back end.** Whatever else is thrown where the camera is made, in `do_open` or in `do_arm` (a maker's own error, `std::bad_alloc`, an `int`)
  is made one, with its words, so that the other eye's camera goes on after a restart. Give it better words yourself. What `report` throws costs the report alone:
  the recording then says that it could not be read, and why. **Everything else is `noexcept`** (`do_next`, `do_set`, `do_stop`, `heat`): what is thrown there and not
  caught there ends the program.
- **It takes exactly one spelling of a serial number, and refuses every other** ("017" for "17"): two trackers, and two eyes, are kept from one camera by the serial as it is
  written. **And it refuses a second open of the same camera**, with `CameraError`.
- **One function, one camera; one thread per camera. The order of opening does not matter.** What two cameras share, a card for one, it keeps inside itself: losing one
  camera leaves the other running, losing the card is `Lost` for each.
- `report` says what the camera itself answered, never what a file asked for.

**What is promised:** `kBackEndInterface` goes up when a back end written before would be wrong now. The number stated is a plain one, and a back end that states another **does
not compile**; the message has both.

### What says which were built in
- `xgaze-track --back-ends` prints `NAME COMMIT`, one a line, and `none` when there are none. The program also says any there are on stderr at its start, and in `facts`
  (`docs/contracts/control.md`).
- **A recording says what read each camera**: the back end and its commit stand in brackets at the end of that eye's `camera_read.read` in `live.json`, which says how the
  camera was asked. The format has no field of its own for it before version 2 (XY-143).

### No release may have one
There is no release step yet. **Whatever makes one must call this**, on each program that takes cameras, and stop where it fails:
```
cmake -DPROGRAM=build/xgaze-track -P xcore/cmake/no_back_ends.cmake
```
It asks the program itself, and fails unless the answer is the one line `none`.
