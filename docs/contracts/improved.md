# A recording read again (format version 0)

What `xgaze-retrack` makes after a session: the same measurements, read again from the video and from the kept pixels by the same
finder, with the recording's own settings or with better ones. For wl-xsavefile, and for anybody who reads a session.

**`version` is 0 until wl-xsavefile has agreed.** `docs/contracts/xeyes-files.md`, which this page goes with, is version 1 and frozen since 2026-12-21;
this page is not part of that freeze.

- Written by `src/record_again.cpp`, read by `wl_xgaze.improved`. `improved.open(storage, number).check(session)` says in words what is wrong.
- The file describes itself: a reader can be built from `improved.json` alone. `tests/test_retrack.py` holds this page to it.
- Ours, from the design's §4.1 and §5. Nothing here comes from OpenIris.

```
xgaze-retrack SESSION STORAGE [--settings FILE]
```

`SESSION` is **one recording's** folder of measurements and `STORAGE` the same recording's folder of video and patches: on the recording PC
before the copy, or on the lab's storage after it. Both must carry the same `recording` id. **A result made on the recording PC before the copy
stays there**: `xgaze-copy` takes the video and the patches and leaves `improved/`, says so, and removes the video, so the result is lost with
the PC's drive and cannot be made again there (XY-034). Run it against the lab's storage after the copy instead. `--settings` takes a file as `xgaze-track` does;
its camera must have the recording's size, rate and µm per pixel.

## Where it lies, and what is a result

```
<storage root>/<path>/improved/1/       beside video/
    improved.json                       what it was made from, with which settings, and what the columns are
    rows.bin                            one row for each row of live.bin
<storage root>/<path>/improved/2.part/  never finished: no result
```

**A folder whose name is a number alone is whole.** It had another name, `<n>.part`, until every byte was on the drive. What a killed
program leaves keeps that name, is no result, and may be removed by hand; its number is not used again. Each re-read makes a new
folder, and none is ever changed. **Nothing that was recorded is opened for anything but reading.**

## `rows.bin`, 448 bytes a row

Row *n* belongs to row *n* of `live.bin`. The first 440 bytes are a row of `live.bin` **with the same columns**, so whatever reads one reads the
other: what was read again stands in its place, and everything else (the pulse, every time, the barcode) is copied. In `improved.json`
the meaning of a copied column begins with "as in live.bin". Then:

| Offset | Type | Column | Meaning |
|---|---|---|---|
| 440 | u8 | `left_source` | what the left eye's numbers were read from |
| 441 | u8 | `right_source` | the same for the right eye |
| 442 | u8 × 6 | `more_reserved` | 0 |

**Sources:** 0 nothing: no image came, or none was kept; 1 video: the whole image, as live; 2 patches.

**Marks** are those of `live.bin`, and one more: **8, not read again: the images that were kept do not say.** Use a number only where its mark is 0.

| Source | Fine (P1 − P4) | Coarse (pupil − P1), pupil, lids |
|---|---|---|
| video | Read and judged as live. An image that came too late live is judged by what it shows | The same |
| patches | P1 and P4 fitted again in their 24 × 24 kept pixels. Not found there: mark 8, for it may have been elsewhere | NaN and mark 8: no kept pixel shows the pupil |
| nothing | NaN; mark 8, or 7 if no image came | the same |

- With the recording's own settings, what was read from video is the same as live, bit for bit, and P1 and P4 read from patches lie
  within 0.002 pixel of it.
- **A P4 from patches is judged with the pupil and the lids as they were found live**, and so is a blink (mark 1), since the patches show
  neither. Settings for the pupil or the lids change nothing there.
- `judged_fine_mark` and `judged_coarse_mark` are the same as the marks: nothing comes late here.
- `blink_padded` is made again from these marks, with the recording's `blink_pad`.
- `settings` is as in `live.bin`, or the given file's number in every row.

## `improved.json`

| Key | What |
|---|---|
| `format`, `version` | `xeyes-improved`, 0 |
| `recording`, `session`, `animal` | as in `live.json` |
| `number` | the folder's |
| `program` | which version read it again |
| `made_lab_ns` | when |
| `byte_order`, `rate_hz`, `blink_pad` | as in `live.json` |
| `rows` | the file, the bytes of a row and its columns, as in `live.json` |
| `marks`, `sources` | what their numbers mean |
| `settings` | `from`: "the recording" or "a file", with the file's name; `number`; every setting of each eye at the start; `changes`: those made during the recording, each used again from the pulse it held from |
| `input` | what it was made from, below |
| `images` | for each eye, how many images `came`, and how many were read from `video`, from `patches` and from `nothing`; `video_of_no_row` were in the video, belong to no row and were not used |
| `closed` | `rows`, and the size and CRC-32 of `rows.bin` |

`input` has `made_by` (the recording's program), `closed` (false: the recorder was killed), `live.bin`, `patches.bin` and, in `video`, each file that was
read: `bytes`, `crc32`, `sum_compared` (false where a killed recorder left none) and `cut_bytes`, the part of a last row or image that was
not whole and not used. `not_there` names video that has a description and no file: those images were read from patches.

## What it refuses, with the reason and no result

A recording that is being made, copied or read again at that moment; folders of two recordings; files that have moved to the lab's storage (give
the folder there); a copy that is not whole; a file whose bytes are not those that were written; settings for another camera; a change of
settings that the rows show and `settings.jsonl` does not have.
