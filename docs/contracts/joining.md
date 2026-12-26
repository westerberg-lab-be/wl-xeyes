# Joining fine and coarse gaze, and the fast saccade rule (version 1)

How one eye's two signals become one gaze without a jump, and the rule that says quickly that a saccade has
started. **These rules run in wl-xcon**, which holds the maps (the design, §4.5). wl-xgaze sends both signals
and joins nothing. wl-xcon owns this contract once it adopts it; until then this file governs.

- The reference is `wl_xgaze/join.py`: `Joiner`, `Fast`, `Crossed`. It fixes the answers, not the method.
- Examples: `tests/golden/join-v1/`, each trace with the reference's answers.
- **Everything here was set and tried on simulated eyes only.** What that gave is in
  `docs/measurements/simulation/`, the `joining` record. It claims no precision and no speed for a rig.

## What goes in

- **One `Joiner`, and one of each fast rule in use, for each eye.** How two eyes become one gaze is wl-xcon's.
- **Degrees, after the maps**: across (right positive) and up, each along its own axis of the flat screen,
  as wl-xcon has gaze today. Times are seconds on the rig's clock: a sample's `mid_ns`.
- **Fine** is P1 − P4 through its map if its mark is 0, else missing. **Coarse** is pupil − P1 through its
  own map, the same way. A position wl-xcon itself does not believe (over 2° off the screen) is missing too.
- **One step for every pulse, in order.** A pulse with no sample is a step with both missing. For several in a
  row one such step is enough, at any time between its neighbors.
- **A new run number means new ones of all three.** The shift is not carried over a restart.

## Joining: `step(t, fine, coarse)` gives x, y and the signal's name

1. **Fine while it is good.** While fine is in use and coarse is good too, keep fine − coarse for the last
   0.5 s (`keep_s`): at 1000/s the newest 500.
2. **When fine goes and coarse is good:** give coarse, moved by the mean of those differences. That mean is
   `shift`. It then stands still until fine has come back and gone again.
3. **Back to fine** on the first sample 50 ms (`back_s`) after the first of a run of good fine samples. A step
   without fine starts the 50 ms again, and what was compared meanwhile is dropped: a P4 that did not last may
   have been a false one. While it is there it also pushes out what is more than 0.5 s older than it, and that does not
   come back when it is dropped: if nothing is left, `shift` stays what it was, None included.
4. **The very first fine sample is given at once**, if no coarse one was given before it.
5. **Fine never seen together with coarse:** coarse is given as it came, and `shift` is None. Show that on the
   console: such gaze may be off by any amount.
6. **Both missing:** nothing is given (two NaN, no name). That says nothing about P4, so an image lost whole
   does not end fine: fine goes on if its next good sample is at most 50 ms after its last. After longer, a
   blink, it waits as in 3. That wait also helps keep out a P4 seen under a half-open lid.
7. **Fine good but still waiting, and coarse missing:** nothing is given.

**When a pupil changes size while only coarse is there, gaze moves and nothing can tell.** The pupil's center
shifts in the eye as it opens and closes, and coarse cannot tell that from the eye turning. The shift stands
still, so all of it goes into gaze: about 0.6° for 1 mm of pupil in an average person, 1.4° in the worst of ten,
by arithmetic from a published figure. Coming back to fine puts it right **in one step of that size**.

**Told the pupil's size as well, it can: `step(t, fine, coarse, pupil_mm)`** (added 2026-12-23, weakness A6; not told, no answer changes, so this is
still version 1). `pupil_mm` is the sample's own. **wl-xcon does not send it yet**, and each step it is left out of is as above.

- While fine is in use and both signals are good, least squares of fine − coarse on the pupil's size, for this eye, since the joiner began; a sample at a time
  ([Welford 1962](https://doi.org/10.1080/00401706.1962.10490022), its title checked on 2026-12-23), so in a fixed amount of work.
- When fine goes, that slope is set, with the mean size over the same 0.5 s as `shift`. Coarse is then moved by the slope for every mm that the pupil
  has changed since. Both stand still until fine has come back and gone again. A step without a size has the last one's.
- **No slope is used** (`slope` is None) before 10 s were learned from, or while the sizes seen spread by less than 0.15 mm (SD), or if it comes out
  steeper than 3° for 1 mm, about twice the worst of ten people.
- **How the 10 s are counted:** the time from each sample learned from to the next, but at most 50 ms (`back_s`) of it. So every gap, settling's too, adds up
  to 50 ms in which nothing was seen.
- It is a straight line fitted to one session. How straight a macaque's is has not been measured.

### While fine settles: `step(t, fine, coarse, pupil_mm, settling)`

Added 2026-12-25, agreed with wl-xcon. In a saccade and for some 50 to 65 ms after it the lens still swings, so fine shows a movement that the eye
does not make. The PI decided that live gaze then goes by coarse (`docs/decisions.md`).

- **`settling` is told, true or false, by wl-xcon**, which finds the saccades. It begins when wl-xcon's detector reports the saccade, and ends a
  fixed time after the saccade's end. That time is a setting of wl-xcon's and **has not been measured yet**. The joiner does not decide when it ends.
- **Danger: an end that is never told.** Gaze then stays on coarse for good, and the joiner cannot notice. wl-xcon must bound settling by time itself, show
  "settling" on the console apart from "P4 lost", and warn when it lasts too long.
- **While it is true, fine is not used**, however good its mark. Coarse is given, moved as in 2, by the pupil's slope too where its size is told. Coarse
  missing as well: nothing is given. Rule 4 does not hold: the first fine sample is not given at once.
- **Fine's own mark goes on being judged.** Fine is given again at the later of two: the first step told false, and 50 ms (`back_s`) after the first of
  the good fine samples in a row. So the 50 ms run inside settling, not after it, and a fine good since long before is back as settling ends.
  Any step without fine starts them again, an image lost whole too, also one just before settling. After any settling fine waits for its
  50 ms, the first fine sample of a session included.
- **What was compared while settling is in neither `shift` nor the slope.** Nor is what came just before it was told, when the eye moved already and nobody
  knew: a difference fine − coarse counts only once it is 20 ms old (`settle_wait_s`) with no settling told since. Told at `t`, the ones from
  `t` − 20 ms on are dropped; those older count. The age goes by the times, not by the number of steps.
- **The 0.5 s of `keep_s` are of differences that count**, back from the newest of them. So they lie up to 20 ms further back, and a session's ring
  holds 0.52 s: at 1000/s 520.
- **When P4 goes without a saccade**, `shift` is the mean of what counts by then. What still waits is not lost: it counts later, for the next shift.
- A P4 good for 50 ms while settling lasted, though it was not given: what was compared of it before settling stays. One that breaks sooner is dropped as in 3.
- **Settling told again before it ended** just goes on. Told again soon after, what waits is dropped and the shift is as it was.
- **Never told, no answer changes**, and nothing waits. **Told on some steps only, the last word stands**, true or false, as a pupil's size does. So a
  step left out while settling settles still. What was compared before the first
  word has counted at once and stays. A refused sample tells nothing. A clock set anew forgets the word; the sample that sets it may tell a new one.

Before the report nobody can know: the first samples of a saccade are given as fine, swing and all.

**A P4 missed in one image costs 50 ms of fine.** At 1000/s, misses scattered over 1% of images leave about 40%
of samples on coarse. So scattered misses matter far more than their number says.

## The fast rules: `step(t, x, y)` gives the time it fired, or nothing

They take the joined gaze, missing where the joiner gave nothing. `t` is the sample they fired on, not the
movement's start.

- **Speed** (`Fast`, 60°/s and 3): three speeds running above 60°/s. A speed is the true visual angle between
  two samples next to each other over the time between them, so it takes four samples. It fires once a movement,
  and again only after three speeds running at or under 60°/s.
- **A line crossed** (`Crossed`, 2): two samples running past the line, after two running on the near side. On
  the line is not past it. Past when `(x − x0)·dx + (y − y0)·dy > 0`, in the same degrees as gaze, so a slanting
  line drawn straight in degrees bends slightly on the screen. It fires once, then not before two running are
  back on the near side. Coming back to fine can carry gaze over a line with the eye still.
- **A missing sample starts the count again**, either way: after it, the speed rule needs four more samples. It
  does not make a movement that has fired fire again.
- **A jump is one speed, however great**, so coming back to fine does not fire the speed rule by itself.

The counts are of samples, so they last half as long at 1000/s as at 500. **In simulation**, for a 10° saccade, the
speed rule fires about 7 to 8 ms after the eye starts at 1000/s and 9.5 to 11.5 at 500. It does not see a saccade
under about 0.8°. In an hour of simulated fixation at 1000/s it never fired at the design's noise (0.0065° on each
axis), 37 times at twice that, and about 74,000 times at four times. Coarse's noise is not known.

## What each may decide (the PI's decisions, `docs/decisions.md`)

- **A hold where only coarse holds is judged, whatever the reason that fine is missing:** settling, P4 lost, or the 50 ms of waiting. The window is then
  widened by that eye's coarse noise, measured at calibration, and the hold breaks if the eye clearly leaves it. It is shown on the console and recorded
  with each trial (the PI, 2026-12-19, XY-084; for settling again on 2026-12-25, "Yes, keep counting", as wl-xcon reports it from its own dialog). That it holds
  whatever the reason is how wl-xcon reads the answer of 2026-12-19 and builds it (2026-12-25). It replaces "holds: fine only".
  - **While `shift` is None** a coarse sample counts as a missing one, and the console says why. So it is until P4 goes, or settling is told, after the
    two signals were good together long enough to count: right after a restart, and also after having been together only while settling or for under 20 ms.
  - *Agreed between the sessions of wl-xcon and wl-xgaze on 2026-12-25, not shown to the PI:* it goes sample by sample, also within one hold: a fine sample
    is held to the plain window, a coarse one to the widened. Only holds widen it: a landing keeps its plain window on either signal. Each trial records
    how much of the hold rested on coarse, and the widening used. A sample that counts as missing falls under wl-xcon's usual limit for missing ones. An eye
    without a noise figure gets the plain window, and the console says so.
  - wl-xcon builds the hold. Nothing of it is in the reference.
- **Other small movements: fine only.** Whether any of them may use coarse was not asked.
- **Past about 10°, coarse decides landings and holds** (the PI, 2026-12-25, "Yes, also far out"): the rule for holds is one for the whole screen. The window
  there is wider, so small drifts of the eye may go unnoticed. It replaces "landings only" (round 4). Other small movements need fine there too.
- **The fast rules may change the screen, never score.** Answers are always scored by the sure rule, wl-xcon's
  own detector, fed every sample. A firing with no sure saccade around it is a false start, counted and shown.

## Numbers that are none, and times that do not go forward

| What comes | What happens |
|---|---|
| NaN or infinity in a position | That signal is missing from that sample |
| A position 90° or more off, to a fast rule | Missing |
| A time that repeats, or is up to 0.5 s before the last | The sample is not used: nothing is given, nothing changes, `refused` rises by 1 |
| A time that is NaN or infinite | The same |
| A time more than 0.5 s before the last | The clock was set anew: start over with this sample, the shift forgotten. So one wild time can stop gaze for 0.5 s at most |
| Any time that goes forward, however far | Taken |

Two times within 1 ns count as equal where a length of time is judged (20 ms, 50 ms, 0.5 s). **Seconds counted from 1970
in floating point cannot tell that:** they lie 0.24 µs apart. So compare whole nanoseconds, or count the seconds from the session's start.

**`refused` is to be shown.** It should be 0.

## The golden traces

JSON, one step to a line: `t`, `fine`, `coarse`, then the answers `x`, `y`, `signal`, `fast`, `crossed` (the time a rule
fired). `null` is missing; `"nan"`, `"inf"` and `"-inf"` are those numbers. The head gives the rules' settings. All
the rules are fed in one chain, as in a session. An answer may differ from the reference's by 1e-8 degrees; a
signal's name or a firing may not differ at all. **Read the columns by the names in the head:** the traces `settling_*` have one more, `settling`,
after `coarse` (`true`, `false`, or `null` for not told), and `settle_wait_s` in the head. **Take that value from each trace's head:** it is a
setting, 20 ms is only its starting value, and `settling_lost_image_before` has 35 ms. `settling_pupil` has `pupil_mm` between the two
(`null`: no size). The others were told neither, and have not changed by a byte. The swing and the false P4s are made up. `tools/try_joining.py --golden` writes them, `--check` compares.

## Not here

- **The 50 ms wait before an answer is scored.** It is welfare item 3 (the design, §7): reward comes 50 ms
  later, and a trial can end as "blink" with neither reward nor error. wl-xcon builds it, and **the PI reviews it
  before any animal**. Nothing in this repository does it, and the 50 ms here (`back_s`) is another number.
- **What a session's version costs.** It must do a fixed amount of work a sample and allocate nothing: a ring of
  differences and a running sum, taken again from the ring now and then so rounding does not build up.

## Changing it

Any change to an answer takes a new version, new golden traces in a new directory, and wl-xcon's agreement.
The settings (0.5 s, 50 ms, 20 ms, 60°/s, the counts) are starting values, to be set again on real recordings. The 20 ms are ours: a guess
until the delay of wl-xcon's detector is measured, and they must be longer than it. At 500 a second they are at the edge already: the sure rule needs 8
samples, 16 ms, by the count in [the ask](../asks/wl-xcon.md#2-joining-fine-and-coarse-and-the-fast-saccade-rule-the-designs-45).

**An input that may be left out, and changes nothing where it is, is no such change:** `pupil_mm` and `settling` were both added within version 1.
So the traces for settling stand in `join-v1` beside the old ones. A new directory would say that an old answer had changed.
