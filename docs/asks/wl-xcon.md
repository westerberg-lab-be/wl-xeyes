# What wl-xeyes asks of wl-xcon

Nothing here is done in wl-xcon by us. Each part names the contract it rests on. Later tasks of the plan
add their parts to this file.

## 1. The live sample (the design's §5)

**Adopt the format, then own it:** [the contract](../contracts/live-sample.md), with the golden files in
`tests/golden/live-v1/`. Until then this repository governs it, and a change wanted there is a change
made here first.

**A reader of its own,** judged by the golden files and against `wl_xeyes.live.Reader`, which is the
reference for which samples are given and what is counted:
- It empties the queue once each refresh, at most 32 samples, without allocating. The reference does
  allocate: it fixes the answers, not the method.
- It times a sample by `mid_ns`, on the clock wl-xcon passes to `poll(at)`. Flag bit 2 says the time is
  only an arrival time.
- A refused message is counted and shown, and changes nothing else.

**A mark for each eye, read as sent.** Each eye carries two: one for P1 − P4 (fine), one for pupil − P1
(coarse). Use the one of the signal in use, and never an eye's number beside a mark that is not 0: it is
NaN. The marks, in the names today's wl-xcon and its calibration block use for why an eye was lost:

| Mark | wl-xcon's reason |
|---|---|
| 0 good | none |
| 1 blink | `blink` |
| 2 P1 lost | `no P1` |
| 3 P4 lost | `P4 lost` |
| 4 pupil lost | `no pupil` |
| 5 late | `other loss`, until wl-xcon adds `late` |
| 6 not believable | `other loss`, until wl-xcon adds `not believable` |
| 7 no image | `missing` |

`said_by` 1 is wl-xcon's `"tracker"`, 2 its `"inferred"`.

**wl-xcon's adapter for OpenIris fills the same format:** tracker 2, `said_by` 2, flag bit 2 set, error
unknown, setup number 0, µm per pixel NaN; a fresh run number each time the tracker's frame count starts
over. It never says blink: the format refuses one that was inferred. `from_openiris` is the example.
