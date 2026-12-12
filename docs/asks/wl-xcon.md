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

## 2. Joining fine and coarse, and the fast saccade rule (the design's §4.5)

Not sent yet. **Adopt the rules, then own them:** [the contract](../contracts/joining.md), judged by the golden traces in
`tests/golden/join-v1/`. The reference, `wl_xeyes/join.py`, allocates; a session's version must not. All of it has been
tried on simulated eyes only.

What was read there first: `saccade.py` (its version 11) and `gaze.py`, on 2026-12-12.

1. **Build the joining**, one for each eye, after the maps. Pupil − P1 needs a map of its own for that. Give it one
   step for each pulse, a step with neither signal where `pulse` or `gap` shows one missing, and start over at a new run
   number. Keep the signal's name with every gaze sample, in the record too.
2. **Holds use fine only**, and so does anything that judges a small movement. Past about 10°, coarse decides landings
   only.
3. **Build both fast rules**, a choice in each task beside the sure one: 3 speeds running above 60°/s, or 2 samples
   past a line. All of these numbers are console settings. They may change the screen. **Score always by the sure rule.**
4. **Count false starts and show them**: a firing at `t` with no sure saccade that began by `t` and had not ended before
   the first of the samples it fired on. Judge that at the trial's end, when the sure rule has seen all it needs.
5. **Feed the sure rule every sample,** in order. Today it is fed one for each displayed frame.
6. **Set the sure rule's sample counts again, with wl-xpreproc**, so both detect alike. It needs 8 samples (`HALF_WINDOW`
   2 and `min_duration_samples` 6): 16 ms at 500/s but 8 ms at 1000/s, half of what it was set for. `warmup_samples` 50,
   `refresh_every` 50 and `history` 1000 halve as well. Better in ms than in samples.
   **Keep `min_duration_samples` above 4:** when gaze goes back to fine it can jump, and one jump is in 4 of that rule's
   velocities running. With 6, as now, a jump alone makes no saccade.
7. **Show on the console:** fine or coarse; coarse "not shifted" while `shift` is None; `refused` if it is not 0.

**The 50 ms wait before an answer is scored is welfare item 3** (the design, §7): reward comes 50 ms later, and a trial can
end as "blink" with neither reward nor error. wl-xcon builds it, in its welfare-reviewed code, and **the PI reviews it before
any animal**. Nothing of it is here.
