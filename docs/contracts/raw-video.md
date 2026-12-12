# Raw video, byte by byte (format version 1)

One image and what is known about it, the same on disk and pushed through a socket. wl-xeyes writes it
and reads it; this file governs.

- Written by `pack` and read by `unpack_image_header` in C++ (`include/xeyes/camera.hpp`), by
  `wl_xeyes/rawvideo.py` in Python. Both accept and refuse the same bytes.
- Example: `tests/golden/raw-v1/three_images.bin`, and the same by name in `three_images.json`, which
  also says how each pixel was made.
- The table below is read by `tests/test_rawvideo.py`. The table and the code cannot disagree.
- Ours. Nothing here comes from another tracker's format.

## The record

48 bytes, then `width` × `height` bytes of pixels, one a pixel, row by row from the top left.
Little-endian, no padding.

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | 4 bytes | | `XIMG` |
| 4 | u16 | | format version, 1 |
| 6 | u8 | `eye` | 0 left, 1 right |
| 7 | u8 | `barcode` | barcode line: 0 low, 1 high, 2 unknown |
| 8 | u64 | `frame` | the camera's frame number |
| 16 | u64 | `pulse` | pulse count |
| 24 | i64 | `camera_ns` | the camera's time at the start of the exposure, ns, on its own clock |
| 32 | u32 | `exposure_ns` | exposure, ns |
| 36 | u16 | `width` | px |
| 38 | u16 | `height` | px |
| 40 | i64 | `arrived_ns` | this PC's monotonic time when the image arrived, ns; 0 not known |

**Refused,** when written and when read: another magic or version, an `eye` or `barcode` outside its
list, a width or height of 0, pixels that are not `width` × `height` bytes. Every other number is taken
as it is.

**The camera's clock is not the PC's.** Only differences between two `camera_ns` of one camera mean
anything here. A frame number left out is an image that was lost.

## A file

Records one after another, with nothing before, between or after them: one camera's images, in the order
they came. It has no header of its own and no count, so a program that is killed leaves a file that is
whole up to its last record. Nothing in the file says which camera made it or how many µm a pixel is.
Whoever plays it says so, with a file of `cameras/`.

- **A cut file** gives every whole image, and then says "cut short": C++'s `FileCamera` as `Ended`,
  Python's `read` as a `CutShort` error.
- **A damaged record** ends the reading, for nothing says where the next one starts.

## A socket

`PushCamera` makes a Unix stream socket and takes one sender.

1. The sender connects and sends one record.
2. The camera gives the image to the program. When the program asks for the next, or stops, the image has
   been used, and the camera answers with the record's frame number: 8 bytes, u64, little-endian.
3. The sender waits for that answer before it sends the next. Then the two stay in step.

The sender closes the socket after its last record. An `arrived_ns` of 0 is filled in with the PC's time;
any other is kept, so a simulation can state its own. A sender that never reads its answers is cut off
once they fill the socket.

## Changing it

Any change takes a new format version and new golden files in a new directory.
