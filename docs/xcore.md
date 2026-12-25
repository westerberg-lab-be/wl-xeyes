# `xcore`, the layer shared with wl-xspectator

`xcore/` holds what wl-xgaze and the behavior cameras (wl-xspectator) both need: cameras, clocks, the room on a drive, the rules of a
restart, and the console's link. It is a CMake project of its own, `wl_xcore`, whose names are in `xcore::`. It knows nothing of the tracker.

- **It lives here and is changed here**, under this repository's review and its clean room (`CLEANROOM.md`), whoever needs the change.
  wl-xspectator uses a commit of `main`, never a copy.
- **It came out of the tracker unchanged but for names.** Branch point: `dc424553b7c4c43f9dbb4aa4efaf313c133c271e`.
  `python tools/xcore_moved.py dc424553b7c4c43f9dbb4aa4efaf313c133c271e` compares every file with what it was and prints the few
  lines that differ. `tests/test_xcore.py` runs that check; in a checkout without history it is skipped, but for the full check.
  **The first change to a moved file** sets `MOVED_AT` in that test to the merge that brought `xcore/` in, so that it goes on checking the move.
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
| `path.hpp` | `Wake`, `Queue`, `Copy`, `Newest` |
| `bytes.hpp` | `ByteWriter`, `ByteReader` |
| `udp.hpp` | `connected_udp` |
| `toml_file.hpp` | `parsed_toml`. Needs `xcore::toml` |
| `barcode.hpp` | `Barcode`, `kErrorUnknown`. New: they were in `include/xgaze/live.hpp`, which now takes them from here |
| `version.hpp` | `version`. New |

**Not in it, though near:** `kAnswerWithinS`, which is `xgaze-run`'s and stays in `src/control_shape.hpp`; `src/trigger_match.hpp`; what a
restart keeps (`src/kept.hpp`); the pictures, the commands, the sender, the recorder and the copy.
