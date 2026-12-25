# Time messages, and what a sample's time promises (version 1)

The tracker's PC and the rig's PC each have a clock of their own. The tracker asks the rig the time, ten times a second,
over the cable the samples take, and puts every sample on the rig's clock with an error. **While a sample says its clock
is trusted, the middle of its exposure is inside that error.** What that rests on is below, and so is when it fails.

- The tracker asks; **the rig only answers**. In C++ `xcore/include/xcore/clock.hpp`; a stand-in for the rig is
  `wl_xgaze/timepeer.py`, until wl-xcon answers (`docs/asks/wl-xcon.md`).
- The table and the example are read by `tests/test_timepeer.py`.
- **Everything here was tried on simulated clocks and a simulated cable.** No two PCs have been measured.

## The message

One UDP datagram, 32 bytes, little-endian.

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | 4 bytes | `XETM` | |
| 4 | u32 | `sequence` | the question's number; runs over to 0 |
| 8 | i64 | `sent` | the tracker's clock, ns, as the question left |
| 16 | i64 | `received` | the rig's clock, ns, as the question came; 0 in a question |
| 24 | i64 | `answered` | the rig's clock, ns, as the answer left; 0 in a question |

    question  58 45 54 4d 07 00 00 00 00 ca 9a 3b 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
    answer    58 45 54 4d 07 00 00 00 00 ca 9a 3b 00 00 00 00 64 4f 24 18 01 00 00 00 96 4f 24 18 01 00 00 00

**What the rig does:** sends each question back to where it came from, its first 16 bytes unchanged, with the two times filled
in. It reads its clock for `received` as soon as it can after the question came, and for `answered` as late as it can before the
answer leaves. Both come from **the clock wl-xcon passes to its tracker's `poll(at)`**, in whole ns, and that must be one that is
never set: on Linux `CLOCK_MONOTONIC`. It answers nothing else, and never an answer (one with `received` or `answered` not 0).

**A slow or a missing answer does no harm.** It widens the error or is left out. A wrong time in an answer does.

**What the tracker takes:** an answer to a question of its own from the last 2 s, beside the time *that* question left, once. Anything
else is counted as refused.

## How the rig's clock is found

Four times make an exchange: `sent`, `received`, `answered`, and when the answer came. A message is never received before it was
sent. So **each exchange proves by itself**, whatever each way took, that the rig's clock was ahead of ours by *no more* than
`received − sent` when the question left, and by *no less* than `answered − came` when the answer came.

1. **The guess:** offset and rate, a straight line through the middles of the quickest tenth of the exchanges of the last 10 s.
2. **The rates:** each two exchanges prove something of the mean rate between them. All of them together leave a narrow range.
3. **The error** reaches from the guess to the further of the two ends proven by **one** exchange of the last second, the one that
   says most, moved to now by the fastest and slowest rate there may be. So it holds with one way slower than the other, and is never
   less than half the quickest round trip.
4. **Two proofs that cannot both be true** mean a clock was set, or ran off. Everything before is dropped and nothing is trusted until
   answers agree again: 10 at the start, 30 after that. 2 s after the last answer, nothing is trusted either; the guess
   goes on, and its error grows.

## How the camera's clock is found

The camera says when each exposure began, by its own clock. This PC sees only when the image came, which is later by the exposure and the
way here. **How long that way takes cannot be learned from arrivals.** It is measured on the bench and stated in the camera's file:

    image_delay_ms = [1.05, 1.15]   # an example: what the quickest image of any half second takes from the end
                                    # of its exposure to this PC's memory: at least, at most

Half the distance between the two is the least error any sample can have. With no such line **no time is promised**: every sample
says when its image came. The quickest image of the last half second gives the offset, the last 10 s the rate, and the same kind of
contradiction says that the camera's clock was set. Of two cameras the one with the smaller error is used. If they put one
exposure at two times, neither is: one of the two files is wrong, and the sample is counted ("two cameras apart").

The middle of the exposure is its start plus half its length.

## What a sample says

| Trusted (flag bit 1) | Arrival time (bit 2) | `error_ns` | Then `mid_ns` is |
|---|---|---|---|
| 1 | 0 | a number | the middle of the exposure on the rig's clock, inside the error: **the promise** |
| 0 | 0 | a number | the same, as far as is known: the rig is silent, or has not answered often enough. No promise |
| 0 | 1 | unknown | when the image came. On the rig's clock if it has answered, or else on the tracker PC's |

**With an eye box, bit 1 is also off where it is in doubt which pulse an eye's image belongs to.** Each eye's `pulse_mark` then says whether that
eye may still be used ([the live sample](live-sample.md#the-mark-of-each-eyes-pulse)). No tracker states it yet: it is 0.

`sent_ns` is on the same clock as `mid_ns`, and never before it.

**Times only go forward within a run, and never repeat:** each is at least 1 ns after the one before (joining refuses a time that repeats,
`joining.md`). If the rig's clock turns out to be behind what was sent, the samples' times go on at half speed until it has caught up, and
the error has their lead added. The same holds where a sample with its exposure's middle follows one with its arrival, which came half an
exposure and the camera's delay later (1.7 ms at 1000/s with a delay of 1.2 ms): the time from one to the next is then counted by their
arrivals. That happens about half a second into every run whose rig answers before the cameras' clocks are known, and after any pulse
that has no middle. If it turns out to be another by more than half a second, either way, the
samples go over to it at once **with a new run number**. So there is nearly always one new run when the rig first answers, and one when
its PC has been started again.

## What the promise rests on

1. **Neither clock is set.** Both are monotonic clocks, which no one can set, so this fails only when a PC or the program that answers
   is started again, or a PC slept.
2. **The two clocks' rates differ by no more than 500 parts per million, and that difference changes by no more than 20 in 10 s.** Plain
   PC clocks warming up stay well inside. **A time service that drags a clock along does not** unless it is told to go
   slowly (`docs/asks/wl-stack.md`): `CLOCK_MONOTONIC` cannot be set, but its rate can be changed.
3. **The rig's two times are true:** `received` not before the question came, `answered` not after the answer left, one clock.
4. **The camera's `image_delay_ms` is true** in every half second.

**When 1 fails, the samples sent until the next answer comes are wrong and do not know it.** The next answer shows it, 0.1 s later
as a rule and within 1 s in every simulated case. A step too small to tell from a slow answer may never be shown: it is inside the
error again within about a second, for the error looks no further back. So:

- **On line,** use the flag as it comes.
- **For an analysis,** do not count as promised the second before the trust ends or the run number changes. `promised` in
  `wl_xgaze.files` is that, from the recorded files alone (`docs/contracts/xeyes-files.md`).

## Changing it

Another layout takes another magic. Another rule for what a sample's flags or error mean changes the live sample's contract too.
