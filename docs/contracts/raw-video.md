# Raw video, byte by byte (format version 2)

One image and what is known about it, the same on disk and pushed through a socket. wl-xgaze writes it
and reads it; this file governs.

- Written by `pack` and read by `unpack_image_header` in C++ (`xcore/include/xcore/camera.hpp`), by
  `wl_xgaze/rawvideo.py` in Python. Both accept and refuse the same bytes.
- Examples: `tests/golden/raw-v2/` holds three images in each of `mono8`, `mono10p` and `mono16` (12 bits), and the same
  by name in a `.json` beside each, which also says how each pixel was made (`tools/make_golden_raw_v2.py`). Version 1 is `tests/golden/raw-v1/`.
- The table below is read by `tests/test_rawvideo.py`. The table and the code cannot disagree.
- Ours. Nothing here comes from another tracker's format.

Version 2 came on 2026-12-13, before version 1 of the session's files: the PI let each camera keep more than 8 bits a
pixel ("allow it, decide per camera"), and asked for each input line's state, the camera's count of its triggers and the
gain as applied in each image (G2, G15 of `docs/superpowers/specs/2026-12-13-spec-completeness-review.md`). **Version 1
is still read**, by both languages, and is never written again.

## The record

72 bytes, then the pixels, row by row from the top left, as `pixel_format` lays them out ("Pixels"). Little-endian, no
padding.

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | 4 bytes | | `XIMG` |
| 4 | u16 | | format version, 2 |
| 6 | u8 | `eye` | 0 left, 1 right |
| 7 | u8 | `barcode` | barcode line: 0 low, 1 high, 2 unknown |
| 8 | u64 | `frame` | the camera's frame number |
| 16 | u64 | `pulse` | pulse count |
| 24 | i64 | `camera_ns` | the camera's time at the start of the exposure, ns, on its own clock; −2^63 not known, and any from 2^61 on, either way, is read as not known ("The camera's clock") |
| 32 | u32 | `exposure_ns` | exposure, ns |
| 36 | u16 | `width` | px |
| 38 | u16 | `height` | px |
| 40 | i64 | `arrived_ns` | this PC's monotonic time when the image arrived, ns; 0 not known |
| 48 | u8 | `bits` | of each pixel: 8, 10, 12 or 16 |
| 49 | u8 | `pixel_format` | how the pixels are laid out: 0 `mono8`, 1 `mono10p`, 2 `mono12p`, 3 `mono16` |
| 50 | u16 | `lines` | each input line's state as the image was exposed, line k in bit k: 1 high |
| 52 | u16 | `lines_read` | which lines the camera read: a 0 in `lines` means low only where this has a 1. 0: none read |
| 54 | u16 | | reserved: 0 when written, not looked at when read |
| 56 | u64 | `triggers` | the camera's own count of the triggers it took, this image's included; 2^64 − 1 not known |
| 64 | i32 | `gain_mdb` | the gain as the camera applied it to this image, in thousandths of a dB; −2^31 not known |
| 68 | u32 | | reserved: 0 when written, not looked at when read |

**Refused,** when written and when read: another magic or version, an `eye` or `barcode` outside its
list, a width or height of 0, a `pixel_format` outside its list or `bits` it does not hold, and pixels that
are not as many bytes as "Pixels" says. Every other number is taken as it is.

**The camera's clock is not the PC's.** Only differences between two `camera_ns` of one camera mean
anything here. **A camera may give no time at all.** Then −2^63 is written (`kCameraTimeUnknown`,
`CAMERA_TIME_UNKNOWN`). Whoever reads takes every `camera_ns` of 2^61 or more, or of −2^61 or less, as no time
(`knows_time`), as the session's files do. 0 is a time. A step to or from no time says nothing of when: ask before
taking a difference, which could also overflow. A file whose records have neither a camera's time nor an `arrived_ns`
says nothing of when its images came, and is played all at once.

**An image that came incomplete is never a record.** A camera back end says so in place of the image (`Broken` in
`xcore/include/xcore/camera.hpp`), with no pixels, and nothing of it is written or pushed. In a file it is a pulse left out, as a
lost one is.

A frame number left out is an image that was lost; `triggers` tells a trigger the camera took
and sent no image for from one it never took (XY-002 fills it in from a real camera).

The extra 24 bytes against version 1 cost 24 × 2000 × 3600 ≈ 173 MB an hour of full video at 1000 images a second an eye,
arithmetic and not a measurement.

### Version 1

48 bytes: offsets 0 to 47 as above, with 1 at offset 4. Its pixels are `width` × `height` bytes, one a pixel. It reads as
`bits` 8, `mono8`, `lines` and `lines_read` 0, and `triggers` and `gain_mdb` not known. A version-1 record is never
written by the tracker; `wl_xgaze.rawvideo.pack(record, version=1)` writes one for tests.

## Pixels

Row by row from the top left, the pixels as one string, `width` × `height` of them:

| `pixel_format` | `bits` | Bytes of an image | Pixel k |
|---|---|---|---|
| 0 `mono8` | 8 | `width` × `height` | byte k |
| 1 `mono10p` | 10 | ⌈`width` × `height` × 10 / 8⌉ | bits 10k to 10k + 9 of the string, packed |
| 2 `mono12p` | 12 | ⌈`width` × `height` × 12 / 8⌉ | bits 12k to 12k + 11 of the string, packed |
| 3 `mono16` | 10, 12 or 16 | 2 × `width` × `height` | bytes 2k and 2k + 1, little-endian; the bits above `bits` are 0 |

**Packed**: the pixels are one string of bits, least significant first. Pixel k's bit j is the string's bit k × b + j, b
its `bits`, and the string's bit i is bit i mod 8 (0 the least significant) of byte ⌊i / 8⌋. An image's last byte is filled
with 0s above its last pixel. The layout is meant to be GenICam's `Mono10p` and `Mono12p` (Pixel Format Naming Convention),
so that a camera's bytes can be stored as they came: UNVERIFIED, for nothing here was read against that standard or a camera
yet (XY-002).

**The tracker finds in 8 bits.** Each pixel's highest 8 bits are what the finder sees (`to_eight`), and its settings are in
those levels. Patches keep every bit (`docs/contracts/xeyes-files.md`, "patches.bin").

## A file

Records one after another, with nothing before, between or after them: one camera's images, in the order
they came. It has no header of its own and no count, so a program that is killed leaves a file that is
whole up to its last record. Nothing in the file says which camera made it or how many µm a pixel is.
Whoever plays it says so, with a file of `cameras/`. Each record says its own version and size; the tracker writes
records of version 2 only, all of one camera's format.

- **A cut file** gives every whole image, and then says "cut short": C++'s `FileCamera` as `Ended`,
  Python's `read` as a `CutShort` error.
- **A damaged record** ends the reading, for nothing says where the next one starts.

## A socket

`PushCamera` makes a Unix stream socket and takes one sender.

1. The sender connects and sends one record, of version 1 or 2, of the camera's pixel format.
2. The camera gives the image to the program. When the program asks for the next, or stops, the image has
   been used, and the camera answers with the record's frame number: 8 bytes, u64, little-endian.
3. The sender waits for that answer before it sends the next. Then the two stay in step.

The sender closes the socket after its last record. An `arrived_ns` of 0 is filled in with the PC's time;
any other is kept, so a simulation can state its own. A sender that never reads its answers is cut off
once they fill the socket.

## Changing it

Any change takes a new format version and new golden files in a new directory.
