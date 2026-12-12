# What wl-xeyes asks of wl-xpreproc, and what it answered

Asked and answered 2026-12-12, on the design's §4.4 and §5. Nothing is built or scheduled there; its
side starts with the PI's go-ahead when the plan's Task 6 comes. **Task 6's builder reads this first.**

## Settled
1. **The folder's name is `xeyes`.** It counts as an acquisition system there, because it carries the
   barcode, so it needs its own `DONE` marker. **Until their reader is merged, no real session may name
   `xeyes` in a manifest or a DONE:** it would be refused as unknown.
2. **wl-xpreproc applies its own blink pads.** Its 50 and 80 ms were measured from the frame where the
   pupil is lost; our blink starts earlier, when the lid begins to close, so the pads must be measured
   again on our recordings, perhaps separately for pupil − P1. **The file holds the blink mark without
   pads**, with each eye's reason on every sample. A padded mark, if written, is a column of its own.
   The mark sent live and any later, exact mark are two columns if they can differ.
3. **`live.json` says of the barcode** which bit it is, its polarity, and when in the exposure it is read.
4. Its archive treats every `*.bin` as a SpikeGLX file today and refuses a session holding `live.bin`.
   It fixes that with the reader.
5. Its rules that count samples are checked one by one for 1000/s, not only rescaled.

## Open, for Task 6
1. **Full video cannot pass through its ingest**, which reads every file DONE lists again, or its archive,
   which copies every file in the session's folder. So `video/` and `patches.bin` live outside that
   folder, or are listed by path, size and checksum. **The PI's decision, with the NAS plan.**
2. **Nothing DONE lists may change afterward.** Compressing the minute files and adding `improved/<n>/`
   both would. Either DONE waits for the compression, or those files are not under it.
   Our proposal, which wl-xpreproc accepts: `xeyes/` holds the measurements, closed and marked DONE when
   the session ends. Video, patches and `improved/` live **outside the whole session folder**, since its
   archive copies every file under that folder, listed or not: a separate tree keyed by the same session
   id. `xeyes/` says where they are, as a path relative to a named storage root, never a machine's path.
   Their checksums stay with them, as they are not final when DONE is written.

## The golden session it needs
At 1000/s and at 500/s. In each eye: one blink, one loss of P4 alone, one dropped frame, one late sample.
