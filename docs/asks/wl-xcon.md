# What wl-xgaze asks of wl-xcon

Nothing here is done in wl-xcon by us. Each part names the contract it rests on. Later tasks of the plan
add their parts to this file.

## 1. The live sample (the design's §5)

**Adopt the format, then own it:** [the contract](../contracts/live-sample.md), with the golden files in
`tests/golden/live-v1/`. Until then this repository governs it, and a change wanted there is a change
made here first.

**A reader of its own,** judged by the golden files and against `wl_xgaze.live.Reader`, which is the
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
`tests/golden/join-v1/`. The reference, `wl_xgaze/join.py`, allocates; a session's version must not. All of it has been
tried on simulated eyes only.

What was read there first: `saccade.py` (its version 11) and `gaze.py`, on 2026-12-12.

1. **Build the joining**, one for each eye, and hand it the pupil's size (`pupil_mm`, from the same sample; added 2026-12-23, [why](../contracts/joining.md)), after the maps. Pupil − P1 needs a map of its own for that. Give it one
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

## 3. Answering time messages (the design's §5)

Not sent yet. [The contract](../contracts/time-messages.md), with an example in bytes. `wl_xgaze/timepeer.py` is a whole answerer in
about 30 lines and may be copied. What was read there first: `gaze.py`, `run.py`, `welfare.py` and ADR-0009, on 2026-12-12.

1. **Say which clock `poll(at)` is on, and make it the rig PC's `CLOCK_MONOTONIC`**, in Python `time.monotonic()`. Today `at` is
   `started_at + frame * frame_period`, session time, and `started_at` is 0.0: nothing ties it to a clock another PC can ask. A
   session on our samples needs `started_at` to be that clock's reading at frame 0, **and `frame * frame_period` to be held against the
   real flips**, or the two drift apart. Not the welfare code's clock, `CLOCK_BOOTTIME`, and not lab time, which can be set.
2. **Answer each question from that clock, on UDP,** at a port of its own. Read the clock right after the message is received, and again
   right before the answer is sent. **Not once a frame:** a question that waits for the next refresh makes every sample's error up to a
   frame wide. A small thread or process of its own, blocked on its socket, is enough: ten questions a second, 32 bytes. Any process
   on that PC reads the same clock.
3. **Read the flags as [the table](../contracts/time-messages.md#what-a-sample-says) has them.** Only bit 1 is a promise. Without it, wl-xcon decides
   whether a trial may go on, and shows it.
4. **A new run number is another clock or another count.** Forget the samples before it, as already asked in part 1.
5. **In the record,** keep each sample's `error_ns` and flags. An analysis leaves out the second before a trust that ends, or before a
   new run.

If the answers stop, the samples go on, and say so after 2 s. So this can be built after part 1.

## 4. The commands, the small pictures and the eye pages (the design's §3 and §6)

Not sent yet. [The contract](../contracts/control.md), judged by the golden pairs in `tests/golden/control-v1/`. The pages are drawn as mock-ups
in `docs/mockups/` (open `always.html` in a browser): **the PI judges them first**, and what is built then is what was agreed. What was read there
first: `web.py`, for how its pages look and are built, on 2026-12-12.

1. **Send `apply` at the end of every trial, before the next one starts**, with the last pulse of the trial as `pulse`. Without it no change of a
   setting ever happens, and it is what keeps one from happening inside a trial. Not in a trial loop: it waits for an answer.
2. **Open with the session's own id.** `open` gets the session's `xeyes/` folder, the session's id, the animal's, and the name of a person. The files
   carry them, so a folder copied to the wrong place is caught.
3. **Ask `state` once a second, from a process that draws nothing for the animal**, and show `warnings` as they are. Show a refusal's `why` as it is too.
4. **A person's act stays one.** `accept` and `open` carry the name of who clicked. `person_at_rig`, for a move of a camera, is true only for a
   confirmation of that one move. "automatic" is refused as a name.
5. **The lamp's levels are `facts`' list, as a choice.** No field to type in, no slider. At setup offer `first_w_m2` (2) first, as a choice
   that a person still has to make: send `lamp` only when a person chose a level. The level is welfare item 2.
6. **Draw the small pictures from `left/small` and `right/small`**, and subscribe to a full one only while it is enlarged.
7. **Build from `facts`' `settings`** the page of all settings: each has its name, meaning, unit, limits and step.
   **And from `facts`' `warn`**, in the same shape, the lamp warning's dead band (`lamp_dim_band`, XY-072), set with `warn` and not with `set`: it
   takes effect at once, also in a session, and changes no sample. It is welfare item 2's warning, never the lamp.
8. **What the pages need that is not ours to give:** which dots each signal covered and the warning about a task's targets (wl-xcon's own
   calibration and task); false starts of the quick saccade rule (part 2 above); the history of the daily check and the date of the light meter
   (wl-xcon keeps them: `check` gives today's numbers only).
9. **Before `open`, ask `check` with "storage" and the hours planned**, and show its `warnings`: they say when not even condensed video, which
   sessions keep, fits for the planned hours. Whether full video would fit, for a burst, is in `fits` and `hours_left`, and is no warning. The hours left, what the recorder gave up as the drive filled, and the files that wait for the lab's storage are in `state`.
10. **What is drawn there and not built here yet:** the trembling of gaze and the model eye's check, which need a calibration and the motor. `state` says null, or `check` refuses, until then.

## 5. The pause and the restart (the design's §7; welfare item 1)

Not sent yet. [The contract](../contracts/faults.md) has every fault, what is sent meanwhile and what is true after. What was read there first:
`taskd.py`, `run.py`, `link.py` and `web.py`, for how a session pauses today, on 2026-12-13.

**The pause between trials is yours to build, and the restart is built here. Together they are welfare item 1: the PI reviews both halves, as built,
before any animal.** It belongs in the welfare-reviewed code, because it decides how long an animal sits without being able to earn anything.

The rule: **no trial starts without an eye signal, the session waits by itself and goes on by itself, and nothing about a trial under way changes.**

1. **Before each trial, at the boundary where a pause is taken up today, ask: is the signal there?** It is, if
   - the newest sample is younger than 0.1 s, and samples have come without a break of more than 0.1 s for the last 0.5 s, all with one run number; and
   - the signal that the task needs (fine for holds) was good in at least one of them, in the eye or eyes it uses. Closed eyes are no fault: an animal
     that blinks for long is for the tasks' own rules, so judge this over the last 10 s, not over one blink.

   Decide it from the samples alone. `state` says why, and never whether. All four numbers are console settings.
2. **Is it not there, pause by itself**, with the loop that a person's pause has: the housekeeping, the limits and the clocks go on. Keep the two apart:
   - It is a pause of its own, "waiting for the eye tracker", with its own start. **It never ends a person's pause, and a person's `resume` does not end it.** Both may
     hold at once, and the session goes on when neither does.
   - The screen shows what it shows between two trials. Nothing is drawn for the animal to look at, and **nothing is given**: no reward is owed
     for the wait. A manual reward stays what it is, a person's, while paused.
   - The time counts for every limit that a person's pause counts for, the cage-to-cage limit above all. If you want a limit of its own ("after 5 minutes say
     so loudly"), it is a warning.
3. **Ask `state` once a second meanwhile**, from a process that draws nothing, and show `reason` and `warnings` as they are: "waiting for the eye tracker:
   it was killed (signal 9)". A `state` without an answer within 2 s is "the eye tracker's program does not answer".
4. **`running` "stopped": stay paused, and say it as loudly as the console can.** One button, "start the tracker again", sends `restart` with the name of
   who clicked. **Never send it by itself in this case**: three restarts did not help, and a person should look at the rig.
5. **Going on:** the same rule as in 1, held for 0.5 s without a break. Then
   - **if the run number is another one** than at the last good sample: forget every sample before it (part 1), and **check the drift at the next central fixation**. Above
     the limit: warn, and leave what to do to the person. Nobody's calibration is changed by itself;
   - the trial that comes next is the one that was due. A trial lost to the fault is `TRACKER_LOST`, as today, and what is done about such a trial
     (shown again, not counted) is as today.
6. **In a trial nothing is new.** The grace in `tolerances.tracker_lost` ends it. A position is never carried over: no sample is no gaze, also if an
   earlier one is in some buffer. **Tried here with your own rules:** `tests/test_faults.py` kills the tracker in the third trial of a simulated session. That
   trial ends as `TRACKER_LOST`, no position is read in the gap, and the trials after it score.
7. **A lost camera:** `state`'s `eyes.left.camera` (or `right`) is no longer "running". If the task can do with the other eye, go on. **Send `restart` once, at a
   trial's end, before `apply`**, with `who` "wl-xcon", and wait as in 2 to 5. Is the camera still gone after that, do not send it again: the console
   says so, and a person decides.
8. **Write down** in the session's own record: each wait's start and end, the reason as `state` gave it, the run numbers before and after, and the drift
   found. The tracker's files have `restarted` with the same reason and count, and a recording for each start.
9. **If the link was cut**, all of the above happens too, and after it the run number is the same: no drift check is needed, and the files have the samples
   that you missed.

**To decide with the PI:** whether a session that has waited for long ends by itself, and after how long.

## 6. What only wl-xcon can write down, and one id for the optics (the completeness review of 2026-12-13)

Rests on [the live sample](../contracts/live-sample.md), [the files](../contracts/xeyes-files.md) and [the commands](../contracts/control.md).

1. **Keep your calibration maps under our `optical_setup`.** Every live sample now carries it, a u32 at byte 36 of the header (it was reserved, and
   0 there means "not stated", so a reader that ignored it is still right). It is the same number while the setup, both eyes' optics and the lamp stay
   as the settings' file states them, and another as soon as any of them changes: a lens, a focus ring, a filter, the lamp's LED or its ND filter.
   `eye_maps.jsonl`'s `optical_setup` would take it as it comes, and **a map is used only for samples of its own id**. A sample with 0 has no id:
   whether a map may be used for it is yours to say (a setup whose file does not state its optics yet, and OpenIris's adapter, which sends 0).
   Example: `tests/golden/live-v1/optical_setup_stated.bin`, the same number as the golden sessions' `live.json`. If your key is text, write the number
   in decimal.
2. **Write down what you received, and when.** UDP loses samples and the repeat in each message fills some of them, so what wl-xcon saw is not
   what our files hold. To replay the joiner, the fast rule and each gaze decision afterward, keep in the session's own record, for each sample that
   reached you: its `pulse`, its `run` and `received_at` on the rig's clock (the one `poll(at)` uses); and for each refresh, the newest pulse read. About
   58 MB an hour at 1000 a second. Only wl-xcon can write this.
3. **Give each hold in `eye_maps.jsonl` its first and last pulse**, with its `run`, or its span on the rig's clock, beside the raw reading it keeps today.
   A recording read again later (`docs/contracts/improved.md`) may place P1 a little otherwise, and the map then no longer fits its `fine`; with the
   spans the holds can be read again from `rows.bin` and the map fitted again. And please confirm that its `at` is on the `poll(at)` clock, the one
   `mid_ns` is on.
4. **Say when the session is over.** `close` takes `over`: true on the last `close` of a session. The recording gets a `session_over` line, and the tool
   that copies to the lab's storage may then write the session's DONE once all of it is there. Without it, nothing tells that tool that no recording
   will follow.
5. **Say which eyes see the screen.** `open` takes `viewing`: "both", "left" or "right", where a filter put by hand covers the other eye. It goes into
   the files; left out, they say nobody said.

