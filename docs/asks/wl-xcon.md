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
   **Tell it `settling`** on every step, true or false (added 2026-12-25, agreed; your XC-978, [the rules](../contracts/joining.md#while-fine-settles-stept-fine-coarse-pupil_mm-settling)): true from
   your detector's report of a saccade until a fixed time after its end, a setting of yours that has not been measured. Mark it in your files too. The traces are `settling_*.json`.
   **Bound it by time yourselves.** If its end is never told, gaze stays on coarse for good and the joiner cannot notice. Show "settling" apart from "P4 lost", and warn when it lasts too long.
   **Measure your detector's delay:** `settle_wait_s`, 20 ms, must be longer, and by the count in 6 (16 ms at 500/s) it is at the edge there.
2. **A hold where only coarse holds is judged, whatever the reason that fine is missing**, in a window widened by that eye's coarse noise, sample by sample; a landing keeps its plain window. For each trial, record how much of the hold
   rested on coarse and the widening used ([the PI's rule and what we agreed](../contracts/joining.md#what-each-may-decide-the-pis-decisions-docsdecisionsmd),
   2026-12-19 and 2026-12-25; it replaces "holds use fine only"). Anything else that judges a small movement uses fine only. Past about 10°, coarse decides landings
   and holds: one rule for the whole screen (the PI, 2026-12-25, "Yes, also far out").
3. **Build both fast rules**, a choice in each task beside the sure one: 3 speeds running above 60°/s, or 2 samples
   past a line. All of these numbers are console settings. They may change the screen. **Score always by the sure rule.**
4. **Count false starts and show them**: a firing at `t` with no sure saccade that began by `t` and had not ended before
   the first of the samples it fired on. Judge that at the trial's end, when the sure rule has seen all it needs.
5. **Feed the sure rule every sample,** in order. Today it is fed one for each displayed frame.
6. **Set the sure rule's sample counts again, with wl-xsavefile**, so both detect alike. It needs 8 samples (`HALF_WINDOW`
   2 and `min_duration_samples` 6): 16 ms at 500/s but 8 ms at 1000/s, half of what it was set for. `warmup_samples` 50,
   `refresh_every` 50 and `history` 1000 halve as well. Better in ms than in samples.
   **Keep `min_duration_samples` above 4:** when gaze goes back to fine it can jump, and one jump is in 4 of that rule's
   velocities running. With 6, as now, a jump alone makes no saccade.
7. **Show on the console:** fine or coarse; coarse "not shifted" while `shift` is None, and that a hold then counts it as missing; an eye without a coarse noise figure; `refused` if it is not 0.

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
   whether a trial may go on, and shows it. **One exception, with an eye box:** where bit 1 is off only because a pulse is in doubt, each eye's
   `pulse_mark` says whether that eye is used (part 7.4, point 1).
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
   **With the eye box, "the end" means wholly over** (added 2026-12-25; part 7.4): the 50 ms blink wait has passed, the trial is scored, and its reward, if it
   earned one, has been ordered. Sent earlier, it could take an eye away inside that wait.
2. **Open with the session's own id.** `open` gets the session's `xeyes/` folder (it is `xgaze/` with version 2 of our files; until then it stays `xeyes/`), the session's id, the animal's, and the name of a person. The files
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
   **One exception, with the eye box** (added 2026-12-25; part 7.4): an eye that the answer to `apply` named in `starting`. For that eye wait for `state`, since its samples look
   good while it is in doubt which pulse they belong to.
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

**After the pause you wait for a person (your answer, 2026-12-25):** by your PI's rule it is your normal pause, and a person lets the session go on. That replaces "goes on by itself" above and "Going on" in point 5, which then says when you may offer it. The tracker goes on by itself as soon as it can, and sets no limit on your wait.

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
   will follow. **It is your word, and does not mean that everything is written** (2026-12-25): that is in `state`, whose `recording` has `closing` true until the files are finished, and then in `last_recording`, whose `whole` says whether every file was closed in order.
5. **Say which eyes see the screen.** `open` takes `viewing`: "both", "left" or "right", where a filter put by hand covers the other eye. It goes into
   the files; left out, they say nobody said.

## 7. The eye box: the head, the lamps, and an eye that is started again (2026-12-25)

**What this is about.** A box in the booth will start the eye cameras and light the lamps: the *eye lamp*, which the tracker needs, and the *behavior lamps*, which the
behavior cameras need. The eye lamp is safe for a head at one known distance only. So it may be lit for a head that is fixed, or in an empty booth, and never for a free
head. The box cannot see a head: it knows what a person told your console. Nothing of the box is built yet. What we ask rests on [its design](../superpowers/specs/2026-12-24-eye-box-basler-changes.md)
and [its plan](../superpowers/plans/2026-12-25-eye-box.md); the new commands will be in [the commands](../contracts/control.md) when they are built (the plan's Tasks 15 to 19).
**7.1 to 7.3 and 7.8 are welfare item 2 and 7.4 is welfare item 1: the PI reviews your half and ours, as built, before any animal.**

You answered all of it in writing on 2026-12-25 (as it stood at 4d678a9). **Everything here is agreed**, also the two points that came up in writing it
down: what to do while the two figures of the count check are not measured (7.4, point 6), and `head` in a session without eyes (7.2b). `box_memory` and what the box does after a loss of power and after repeated restarts (7.2c; 7.3, points 4 and 9) came later the same day, and you agreed to
them then.

**New since your agreement (2026-12-25).** Agreed with you the same day: `order` and `highest_order` (7.8), the connection dropped after an unanswered request that lights (7.2b, 7.8), and the 0.5 s after which you warn (7.3, point 3). **Accepted by you at f3cba6b:** the word `box_restarting`, `lamps_dark` in the answer to `head` "free" (7.3, point 3), and the new sentence of `box_silent` (7.2).

**"60 s of silence" is always the silence of our own programs towards the box:** the tracker or `xgaze-run` hangs, or the link to the box is cut. It is never yours. When wl-xcon falls silent, nothing goes
dark (the PI, 2026-12-25; 7.3, point 8).

### 7.1 Opening a session: **agreed**

**You correct XC-958 and XC-185 in your next branch.** XC-958 (branch `after-calibration`, read 2026-12-25) still plans "a second confirmation on screen before head-fixed counts". The PI replaced it on
2026-12-25: the form's choice is the confirmation (point 1).

1. **The form's choice of head-fixed or head-free is the confirmation**, and there is no second question (the PI, 2026-12-25). Head-fixed lights all lamps at that moment;
   head-free lights the behavior lamps only. One wrong click can light the eye lamp on a free head: the PI knew it when deciding, and staff open a session only after the head is
   fixed. The behavior lamps stay dark in every session until the PI has seen their light where the eyes can come nearest, and released them.
2. **The choice has no default and is remembered from nowhere**, not from the last session and not from the animal. Your form starts empty.
   Two gaps remain by your own word: after an `open` that your side refuses itself, and after the dialog is closed, it still holds the last choice. You will empty it in both, with a test,
   before a lamp depends on it. (Your XC-185, which says that the dialog keeps the last session's choice, is out of date; see above.)
3. **`open` carries it as `head`: "fixed" or "free".** "Chaired, head not fixed" is "free". Anything but exactly "fixed" counts as free, and the answer says so.
4. **Send `open` once, after your own opening has gone through, at once, and never through a queue.** A demo sends no `open`, so no lamp comes on.
   One that is over 5 s old when the tracker comes to it is refused.
5. **A session that you take up again after a restart of yours joins the one the tracker holds:** no new `open`, and no lamp changes. If `state` names another session or
   none, you pause and tell a person.
6. **For as long as it is so, the console shows that the eye lamp is on, at which level, and that the session is head-fixed**, so that a wrong choice is seen. `state` has
   `eye_lamp_on`, `lamp_w_m2` and `head` for it.
7. **A head that is fixed later, in a session opened as head-free,** needs a close and a new opening.
8. **The form can show the level that the eye lamp will open at**: ask `check` with `what` "opening" and the `animal`, and show `lamp_w_m2`. It is the level last set in setup, else the same animal's of
   that day, else the lowest start level, and it stays for the whole session. If `check` does not answer, your form says that the level is not known.

### 7.2 When `open` is refused, or its answer is lost: **agreed**, the table's words too

**What you do.** The console shows our reason and two choices, and no run starts until a person has made one:
- **choose the head's state again**, starting empty, and try once more. The old choice is never sent again;
- **go on without eye tracking**: only tasks that need no eyes, written in your record with who chose it (7.2b).

**What we owe you** (built with the plan's Tasks 15 and 16):
1. **Every refusal of `open` has a fixed word, `refused`, beside `why`, one plain sentence for staff that says what to do.** Show the sentence and act on the word. The words are in
   the table below; one may be added, so treat a word you do not know like any other refusal.
2. **`state` names the session that the tracker holds: `session`, null or a map with `session` and `recording`.** `recording` there is the number that `open` answered with,
   **and stays that number until the close**, also when the tracker was started again and went on in files with a higher number, and also while the session is not recorded.
   So a session of yours that was resumed, or whose answer to `open` was lost, takes both from there and sends no second `open`. `xgaze-run` says the same while there is no tracker to ask.
   This is new: today's `state` has a session only inside its `recording` map, which is null while nothing is recorded, and whose number rises with each restart.

**After a refused `open` all lamps are dark**, also one that was lit for setup, with three exceptions: `session_open`, where the open session stays as it is; `box_silent`, where we go on telling the box
until it answers; and `not_known`, or no answer at all. In the last case and for `session_open`, ask `state` before you show the choices: if its `session` is yours, it is open, and you join it.

**The words and what they say:**

| `refused` | What staff read in `why`, in substance |
|---|---|
| `session_open` | A session is open already (it is named). Close it first, or join it |
| `closing` | The session before is still being closed. Wait a few seconds and try again |
| `change_waits` | A change of settings has not been taken up yet. Wait a second and try again |
| `drive_silent` | The drive for the video does not answer. Check that it is connected, then try again |
| `drive_full` | The drive for the video is full. Copy the waiting recordings to the lab's storage, then try again |
| `no_storage` | The tracker was not told where video goes. Start it with a storage folder |
| `folder_missing` | The session's own folder is not there. Check the lab's drive, or open the session anew in wl-xcon |
| `other_session` | Another session's recordings lie in that folder. Do not use it: open a new session |
| `already_done` | This session is finished and marked complete (`DONE`): nothing can be added to it. Open a new session (7.7) |
| `folder_busy` | The session's recordings are being copied to the lab's storage. Wait until that is done, then try again |
| `cannot_write` | The files could not be made (the reason is named). Check the drives, then try again |
| `cameras_ended` | Both eye cameras have stopped. Start the tracker again, then try again |
| `count_too_high` | The tracker has run for too long to begin a session. Start it again, then try again |
| `count_check` | The pictures of one eye (it is named) do not match the box's pulses, after two tries. Start that eye again, or go on without the proof, which marks its samples |
| `no_animal` | The booth was confirmed empty, and an animal may come now. That confirmation has ended and the lamps are dark. Look at the head, choose, and try again |
| `too_old` | The request waited too long to be safe, or one that you sent later was here first (7.8). Look at the head again, and choose again |
| `no_lamp_level` | There is no measured voltage for this lamp level. Choose another level in setup, or call whoever keeps the light meter |
| `not_watched` | The tracker was started without the program that watches it, so no lamp may be lit. Start it with `xgaze-run` |
| `box_silent` | The eye box does not answer. The lamps may still be on: take the animal out as usual, or do not bring it in, and check the box's fiber and power. |
| `box_restarting` | Not confirmed: the eye box was restarting. All lamps are dark, the behavior lamps too. Confirm again. |
| `box_memory` | The eye box cannot store the confirmation, so the lamps stay dark. Go on without eye tracking, or end the session and restart the box |
| `box_refused` | The eye box refused to open the session (its reason is named). Try once more, then call for help |
| `tracker_starting` | The eye tracker is being started. Wait a few seconds and try again |
| `tracker_stopped` | The eye tracker is stopped, and why is named. Press "start the tracker again" |
| `busy` | The eye tracker has too much to answer. Try again |
| `bad_request` | wl-xcon sent something the tracker cannot read (it is named). This is a fault of the programs: call for help |
| `not_known` | The eye tracker did not answer in time, or stopped before it did. The session may be open all the same: the console looks |

**`head`, `lamp` and `behavior_lamps` are refused with words of the same table:** `too_old`, `bad_request`, `cannot_write`, `box_memory`, `box_restarting`.

The rows from `count_check` to `box_refused` come with the box, and `already_done` is new; the others can happen today, in words that say less about what to do.

**7.2a. Joining a session: agreed.** You compare our `state`'s `head` with the head that you sent last.
- **It is the opposite of what you sent last, is missing, or cannot be read:** no run starts, you send `close` until it is answered, and a person chooses again, from empty.
- **It is "unknown": you do not close.** You join, start no run, and ask a person how the head is; you send the answer as `head`. It is "unknown" after 60 s of silence of our own programs towards the
  box (never yours), until a person has said how the head is (7.3, point 4). The eye lamp is dark meanwhile; the behavior lamps come back by themselves once our programs and the box talk again.

The case behind it: a first `open` with "fixed" was slow, a person then chose "free", and the first one was taken after all, so the eye lamp is on for
a head that was last said to be free.

**What we owe for it:** `state`'s `head` is what was sent last and taken, `open`'s or that of a later `head`, or "unknown" as above; it is never left out. **After `head` "free" it is "free", after `box_memory` too:** it is what a person said last and we took. It is so in a session without eyes too (7.2b), where `without_eyes` is true beside it.

**7.2b. Going on without eye tracking: agreed.** A person chooses it, and you send `open` once more, with a field of its own, **`without_eyes: true`**, beside the `head` that your form says.
- **What it does:** the eye lamp is dark whatever `head` is, and the behavior lamps come on, once the PI has released them. Our files record it as a person's choice, with who made it.
- **When you send it:** only after a settled refusal. After `session_open` you send nothing.
- **After `not_known`, or no answer to an `open` with eyes, you ask `state` until it answers (settled 2026-12-25):**
  - **It names your session:** it is open, and you join it. To go on without eyes you send `close` without `over`, and once that is answered an `open` with `without_eyes: true`, which gets the next recording number.
  - **It names none:** you wait until 5 s after the first `open` was sent, ask `state` again, and only then send the one without eyes. The first is `too_old` by then. If it was on the network for so long that we cannot see its age, it finds your session open and is refused (`session_open`), and lights nothing. An `open` that the network held back until after that session's `close` is `too_old` by its `order` (7.8). And you close the connection that an unanswered `open` went out on for good, before you send anything else.
- **It never fails because of the box (agreed 2026-12-25)**, also if the box is dead, unplugged or does not answer. Our session opens, all our lamps stay dark until its `close`, behavior video is recorded if its cameras run, and `state`'s `warnings` says why. An `open` with eyes is refused as before.
- **Never a third time by itself.** If this `open` is refused for another reason, you show the reason and send nothing more.
- **`head` in such a session.** After 60 s of silence of our own programs towards the box, a person says how the head is here too, and may truly say "fixed". We take either word, with `confirmed` true
  for "fixed"; `state`'s `head` gives the word the person said, with `without_eyes` beside it, so that your comparison (7.2a) holds. The behavior lamps came back by themselves already. **The eye lamp stays dark with both.**

**7.2c. When the box cannot store a confirmation, `box_memory`: agreed (2026-12-25).** The box lights nothing that it could not write down first. This is a settled refusal: show our sentence, and offer no "try again".
- **At `open`:** a person may go on without eyes, and you send the one `open` with `without_eyes: true` (7.2b), which the box cannot make fail.
- **At `head`, in a session that is open:** there is no new command. **You still send `head` "free" when a person releases the head (2026-12-25), and it is never refused:** all lamps are dark and stay so, and the behavior lamps come on only if the box can store it. Of what lights you send nothing by yourself. The session stays open here, the eye lamp stays dark, behavior video goes on, and `state`'s `head` is "unknown" until you send "free", and "free" from then on. You stop waiting for `pulses` and samples, and record from when, and by whose choice, eyes were not
  looked for. If a person asks for eyes back you send `head` as usual, which may be refused with `box_memory` again.
- **What we owe for it:** we do not take such a session for one that hangs, do not close it, and do not warn without end.
- The box is restarted **after** the `close` was answered: it makes no room for new notes while a session is open.

### 7.3 In a session, and at its end: **agreed**

1. **Every command that acts on a session names it by `session` and `recording`**, always: `close`, `apply`, `video`, and in a session `head`, `start_eye`, `go_on_unmatched`
   and `check` with "triggers". The answer has `session_is`: "open"; "closed", which means that it was done before, and nothing changes; or "not known", and nothing changes. So a command that
   comes late never reaches the next session.
2. **`close` is repeated until it is answered**, and until then the console says loudly that the lamps may be on. When the box has not answered us, our own answer says so too, in these
   words: "The lamps may still be on." **A session that nobody wants must be closed, also after a night without power:** else it counts as open, and the behavior lamps come on when the power is back. **`DONE` and `VIDEO_DONE` do not come at the `close`:** the copying to the lab's storage writes them, once all of it is there. Every closed session gets a `VIDEO_DONE` in the end, also one without video; it then says that there is none (corrected 2026-12-25).
3. **When the head is released in a session, send `head` with "free"**, by a person's act. **You may also send it by yourself** some minutes after a restart of your own program, if nobody goes on with the session (how many, the PI decides in your review): then `who` is "wl-xcon", never a person's name. All lamps go dark, and a moment later the behavior lamps come back. No device of ours notices
   a released head. This is never refused, and needs no `confirmed`. **You build a button of its own for it, "The head is released"**, and repeat the command until it is answered; no run that needs eyes starts
   after it. **Our answer comes only when the box has answered that the lamps are dark** (2026-12-25), with `lamps_dark` true. **One exception:** in a session that the box never took (dead or unplugged, 7.2b) we answer at once, with `lamps_dark` null for "not known", and our warning stands; you show that once and do not repeat the command for ever. Without an answer after 0.5 s [ours, not measured] you show "The lamps may still be on. Keep trying, or pull the box's plug." and repeat it. Two times are for your welfare review, and neither is measured yet: from your `head` "free" to the dark eye lamp (`tools/box_free_time.py`), and from the last contact to
   dark lamps when the link is cut, about 65 s by design (`tools/box_silence_time.py`; the plan's Task 30). You never say "dark" because of the second. Your record marks a release by itself when a run or a session ends: that is never sent to us as a person's act.
4. **When all lamps went dark after 60 s of silence of our own programs towards the box (a hang, or the link cut; never wl-xcon's silence), a person must say how the head is before the eye lamp comes back:** `head` with "fixed" and `confirmed` true, or with "free". `state`'s
   `warnings` ask for it. `confirmed` is true only if a person has just confirmed that very thing; no program remembers it or fills it in.
   **You do the same after the box lost its power, and at its third restart within 10 minutes** (the PI, 2026-12-25): `head` is "unknown", a person confirms, you send `head`.
   **After every restart of the box and after every such silence, also when our PC was off for hours, the behavior lamps come back by themselves meanwhile if the session is still open, and only the eye lamp waits** (the PI, later that day: "Come back at any time", "Come back in these cases too", "Behavior lamps come back too"; for the link alone it is our rule): `behavior_lamps_lit` goes false and then true while `head` stays "unknown", so never take it for a confirmation. Not if these lamps had been put out. **So a session that you no longer want must be closed: a `close` that was not answered is repeated, also after our PC has been off.** You send nothing for it. After a short restart of the box's own program all lamps come back by themselves, up to two in 10 minutes.
5. **Setup has a confirmation of its own.** To aim the eye cameras before a session, a person confirms that the head is fixed (`head` "fixed", `confirmed` true); it holds for 30 minutes
   at most, and never counts for an opening.
6. **An empty booth has another one, "no animal"** (`head` "no animal", `confirmed` true), for the light meter, the model eye and focusing: a button and a sentence of its own, not to be taken
   for "fixed". 30 minutes at most. While it holds, show it with the minutes left; `open` is refused.
7. **Send what lights a lamp without a queue, never repeat it, and drop it when no answer comes**: `open`, `head` with "fixed" or "no animal", `lamp` above 0, `behavior_lamps`. We refuse one that is
   over 5 s old, but cannot see how long it waited on your side or on the network. `order` is for that (7.8).
8. **If wl-xcon itself is gone while a session is open, the lamps stay on until a person closes it** (the PI, 2026-12-25). Nothing of ours darkens them. Your page says so plainly when it has
   lost wl-xcon: "The session is still open and the lamps are on."
9. **`state`'s `warnings` stays a list of texts for staff. The codes stand in a list beside it**, of the same length and in the same order, with an empty code where a warning has none (agreed 2026-12-25). We call that list `warning_codes`, a name you may object to. Those of the box:

   | Code | What staff read |
   |---|---|
   | `box_memory` | The eye box cannot store the confirmation, so the lamps stay dark. Go on without eye tracking, or end the session and restart the box |
   | `box_power_lost` | The eye box lost its power, or restarted for a reason it cannot tell. The eye lamp stays dark until a person looks and confirms the head again |
   | `box_restarts` | The eye box restarts again and again. The eye lamp stays dark until a person looks and confirms the head again. Have the box looked at |
   | `box_restart_soon` | The eye box needs a restart soon. Restart it after this session has been closed |

   After a silence of our own programs or the link, `warnings` has, without a code: "Our program or the cable to the eye box was silent for a minute or more. The eye lamp stays dark until a person looks and confirms the head again."

   After that one, `box_power_lost` and `box_restarts` the same text goes on with what our last report says of the behavior lamps: "The behavior lamps came back by themselves.", "The behavior lamps are dark." or "It is not known whether the behavior lamps are lit." We say that they came back only when the box reports them lit.

   **Two more sentences for your page.** When you send `head` or `open` with a confirmation just while the box restarts, we refuse it with `box_restarting`, and the reason that staff read is: "Not confirmed: the eye box was restarting. All lamps are dark, the behavior lamps too. Confirm again." Beside each control of yours that turns a lamp off, in a session with both lamps: "This turns off all lamps in this session. To light them again, confirm the head."

   You agreed to `box_memory` by its name. The names of the other three are ours, and yours to object to.

10. **Two new facts in `state` (agreed 2026-12-25): `behavior_lamps_lit` and `behavior_video_recording`**, each true, false or null. null means that we do not know, for the lamps that the box does not answer: show "not known", never "off". The recording is true only while images are really being written.

### 7.4 An eye whose pictures cannot be matched to their pulses (welfare item 1; it touches item 3)

Both eye cameras start on one pulse. Now and then it can be in doubt which pulse an eye's picture belongs to. Its position is as good as before; its time may be off by one or more
pulses. The PI decided on 2026-12-25: trials go on and are scored, and marked; the eye is started again between two trials; if that fails, the session pauses and a person decides.

**Agreed.**

1. **A mark for each eye in the live sample, `pulse_mark`**, which you score by and write in your record. It is the first byte of the eye block's reserved four, at offset 52; the other three stay reserved.
   It is in [the format](../contracts/live-sample.md#the-mark-of-each-eyes-pulse), with three golden files (`tests/golden/live-v1/pulse_*`); **the tracker writes 0 always until the plan's Task 18 fills it.** Agreed on 2026-12-25 by you and by wl-xsavefile, which reads no live samples itself; wl-sync has no reader of them.

   | `pulse_mark` | It says of this eye |
   |---|---|
   | 0 | Not stated |
   | 1 | It is certain which pulse this eye's image belongs to |
   | 2 | It is not certain. The position is as good as ever; the time may be off by one or more pulses |

   **What we write:**
   - **Flag bit 1 on:** 1 for each eye that has an image, since every pulse is certain then. **0 for an eye without an image:** there is nothing whose pulse could be certain.
   - **Bit 1 off for the pulses alone:** 2 for an eye in doubt, 1 for one that is certain, 0 for one without an image.
   - **Bit 1 off for any other cause** (the clock is not trusted, or `mid_ns` is an arrival)**: 0 for both eyes**, also when a pulse is in doubt as well. So 1 and 2 always mean that the clock is good.
   - An older tracker, OpenIris's adapter and a tracker without an eye box write 0 always.

   **How you read it:**
   - **Bit 1 on:** use the sample.
   - **Bit 1 off:** at 1, use that eye; at 2, score it and record it as marked; at 0 or any other value go by bit 1, so do not use it.

   **No new format version.** The format's own rule allows a reserved byte to be used if 0 means "not stated" and a reader that ignores it is still right. Our two `unpack`s, in Python and in C++, skip these bytes, and
   flag bits 0 and 1 stay off for the pair as they would without the mark. `error_ns` stays the pair's too, so for an eye at 1 beside one at 2 it is wider than it need be.

   **`state`'s `pulses` still decides whether a trial may start** (point 3). The mark is for scoring only.
2. **Send `apply` only when the trial is wholly over:** the blink wait has passed, the trial is scored, and its reward, if it earned one, has been ordered. We start the eye again on `apply`, and cannot see
   any of that. Sent earlier, it could withhold a reward that was earned.
3. **The answer to `apply` names in `starting` each eye that is in doubt.** If the task uses that eye, start no trial until `state` says of its `pulses` **"known"**: the start is done; or **"unmatched"**, which
   only a person's `go_on_unmatched` sets. Ask `state` every 100 ms meanwhile. The samples cannot tell you: they look good all the time. A refused `apply` names the eyes too; without any answer, start no
   trial.
4. **The start has failed when `state` says "off".** The limit is ours, 3 s from `apply`, and `facts` gives it. No time-out of yours starts a trial; your console says how long it has waited.
5. **"Off", or no `state` any more, which counts as "off": pause and warn loudly.** It is the pause of part 5, "waiting for the eye tracker", with its housekeeping and its limits, and no time limit of its own. A person chooses:
   `start_eye` (`who`, `eye`) tries again; `restart` starts the tracker again; `go_on_unmatched` (`who`, `eye`) goes on with that eye's time marked as uncertain and without vergence; or the session ends.
6. **Ask for the count check** (`check` with `what` "triggers") before a session and at each long pause, for only you know of a pause. It holds each eye for a moment, one after the other. If it fails before
   a session we start that eye again and check once more by ourselves; if it fails again, `open` is refused (`count_check`) until a person has read a clear warning and sent `go_on_unmatched`.
   - **What it says (2026-12-25):** `stage`, "running" or "ready"; `passed`, null while it runs, then true or false; and for each eye `eyes.left.passed` and `eyes.right.passed`.
   - **You run it only while no trial runs, and start none before its answer.**
   - **`facts` will give two figures:** the longest that a check can take, after which it counts as failed, and the length of pause from which it is worth running. **Neither is measured.** The bench gives them, with
     the real cameras (the plan's Task 31, `tools/box_check_length.py`).
   - **Until then both are null in `facts`.** You then run the check before a session only and in no pause, and wait for its answer as long as `state` keeps coming, without a limit of your own.
     Your console shows how long it has waited, and **a person may stop waiting: you treat that like a failed check.** Nothing starts by itself; the person chooses again, or goes on without eye tracking.

### 7.5 A session with a free head: **agreed**

The eye cameras run in the dark, so that wl-sync still gets the left one's exposures; nothing is searched for and no picture is kept. Samples come as today,
one a pulse, each eye marked 7 ("no image") and without a number, and `state` says "not looked for". So no format changes and nothing can be read as gaze. You silence your loss warnings and the pause of
part 5 for such a session, and record the eyes as "not looked for".

### 7.6 The rig: **agreed**

All nine go into your rig's specification as requirements, with our UNVERIFIED mark on the connectors of point 1. **None of it is an approval to buy.** From [the eye box design, §13.3](../superpowers/specs/2026-12-19-eye-box-design.md#133-the-wl-xcon-rig-spec) as [changed](../superpowers/specs/2026-12-24-eye-box-basler-changes.md#8-the-booths-crossings-replaces-the-designs-14-table). The eye cameras are tentative; nothing is ordered.
1. **Two coax connectors in the booth's wall panel**, one for each eye camera, that join their shell to the cage and still pass the link's speed. We found connectors rated 12G, but
   insulated ones; one that does both is UNVERIFIED.
2. **Four ST fibers through the wall**, no longer the eight fibers of 2026-12-19: exposure out, barcode in, and the control link's two.
3. **Room for the box** on the booth's frame, low, away from the head and near the camera plate.
4. **A booth outlet and wall space** for its supply, a bought and certified brick of about 100 W in a small metal shield, and for its DC cable.
5. **A bond** from the box to the booth's one earth point.
6. **Insulating mounts** for the camera plate in both positions, and a contact in each position's pin block that codes its number.
7. **At the tracker's PC:** a slot for the capture card and a USB port for the control link's adapter.
8. **The noise test, one device at a time, includes the box and the tracker's PC**, whose supply feeds the eye cameras over the coax.
9. **The speakers in perforated metal from the start, the monitor's mount ready for a shield** (the PI, 2026-12-19): a decision for the whole booth, not ours to build.

### 7.7 The session's files: **agreed**

1. **`open` is refused for a session that has its `DONE`** (`already_done`). Its files are complete and may have been taken over already, so nothing may be added. It is not built yet: it comes
   with the plan's Task 15.
2. **The rig's folder is cleared by a person**, by the list that wl-xsavefile gives, and only after `VIDEO_DONE`. No program of yours or ours clears it by itself. Agreed by you and by wl-xsavefile on 2026-12-25;
   `VIDEO_DONE` was not yet in wl-xsavefile's documents on its `main` that day.

### 7.8 `order`: what you sent earlier is never taken after what you sent later: **agreed (2026-12-25), your idea**

1. **`order` is a whole number from 1 to 2^63 − 1 that always rises**, one counter for all of wl-xcon's processes, written to your disk before you send. It stands only in requests that act on lamps: `open`, `head`, `lamp`, `behavior_lamps` and `close`; not in `state`, `facts` or `check`.
2. **A request that could light is refused with `too_old` unless its `order` is higher than the highest we have seen** (an equal one is old), and with `bad_request` without one. These are `open`, `head` "fixed" and "no animal", `lamp` above 0, and `behavior_lamps` on. An `open` while a session is open stays `session_open` and changes nothing, whatever its `order`.
3. **A request that darkens is never refused for its `order`, or for a missing one**, and it raises the highest.
4. **The highest lies on our PC's disk**, forced there, its folder too, before we light anything. A request that darkens does not wait for the disk to go dark, only to be answered. If the highest is lost or unreadable, only a request that darkens sets it, and nothing is lit until then.
5. **`state` gives it as `highest_order`**, null if there is none. So it is at our very first start too: `head` "free" sets it.
6. **`head` "free" is taken at any time, without a session too**, then without `session` and `recording`: all goes dark, a setup's confirmation ends, nothing is lit, and the highest is set. **In an open session it darkens that session.**
7. **Your part:** after a request that could light and was not answered, you close that connection for good (linger 0). You never repeat one after `too_old`. You compare what we hold with the permission on your own disk.
