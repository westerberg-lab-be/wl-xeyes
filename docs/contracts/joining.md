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
   have been a false one.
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
- **No slope is used** (`slope` is None) before 10 s of both signals good, or while the sizes seen spread by less than 0.15 mm (SD), or if it comes out
  steeper than 3° for 1 mm, about twice the worst of ten people.
- It is a straight line fitted to one session. How straight a macaque's is has not been measured.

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

- **Holds and small movements: fine only.** A coarse sample is a sample the hold did not see.
- **Past about 10°, coarse decides landings only.**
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

Two times within 1 ns count as equal where a length of time is judged (50 ms, 0.5 s).

**`refused` is to be shown.** It should be 0.

## The golden traces

JSON, one step to a line: `t`, `fine`, `coarse`, then the answers `x`, `y`, `signal`, `fast`, `crossed` (the time a rule
fired). `null` is missing; `"nan"`, `"inf"` and `"-inf"` are those numbers. The head gives the rules' settings. All
the rules are fed in one chain, as in a session. An answer may differ from the reference's by 1e-8 degrees; a
signal's name or a firing may not differ at all. `tools/try_joining.py --golden` writes them, `--check` compares.

## Not here

- **The 50 ms wait before an answer is scored.** It is welfare item 3 (the design, §7): reward comes 50 ms
  later, and a trial can end as "blink" with neither reward nor error. wl-xcon builds it, and **the PI reviews it
  before any animal**. Nothing in this repository does it, and the 50 ms here (`back_s`) is another number.
- **What a session's version costs.** It must do a fixed amount of work a sample and allocate nothing: a ring of
  differences and a running sum, taken again from the ring now and then so rounding does not build up.

## Changing it

Any change to an answer takes a new version, new golden traces in a new directory, and wl-xcon's agreement.
The settings (0.5 s, 50 ms, 60°/s, the counts) are starting values, to be set again on real recordings.
