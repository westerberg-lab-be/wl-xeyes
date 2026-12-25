# When something fails (version 1)

What wl-xcon sees in each case, and what it does: for `xgaze-track`, and for `xgaze-run`, which starts it, watches it and starts it again.

- Written by `xgaze-run` (`src/xgaze_run.cpp`), by the rules in `xcore/include/xcore/restarter.hpp`, and by the tracker itself.
- Tried on the running programs in `tests/test_faults.py`, and case by case on a stepped clock in `tests/cpp/restarter_test.cpp`.
- Ours, from the design's §5 and §7. Simulated cameras only, so far: no camera has been unplugged and no lamp dimmed.

**The pause between trials and the restart are welfare item 1. The PI reviews both halves, this one and wl-xcon's, as built, before any
animal.** wl-xcon's half is asked for in [its part](../asks/wl-xcon.md#5-the-pause-and-the-restart-the-designs-7-welfare-item-1).

## What always holds

- **After a fault no position is invented, repeated or carried over the gap.** What was not measured is not sent: an eye without an image
  says so with a mark and has no number, and while there is no tracker there is no message.
- **A new run number is a new beginning.** After a restart the first sample has another run number and a `gap` of 0. A velocity, a hold or
  a landing never reaches across it.
- **Only samples say that the tracker works.** `state` is for people.
- **Never two trackers on one camera.** Another is started only once the system has said that the one before is gone, with all it held.
- **Nothing here turns the lamp up.**
- **Every warning shown is recorded** (PI, 2026-12-13). What `warnings` in `state` says while a recording is open, the recording has, with its
  time, however briefly it was shown: `camera_lost`, `images_dropped`, `lamp_dim` and `cameras_apart` as each begins and ends, judged both at
  the once-a-second look and at every `state`. A fault already there when a recording begins has its line at the first look or `state`
  after it begins, within a second, not among its first lines. What is still shown from before it (`not_taken_up` after a restart,
  `worse_since_change` while that offer stands) is in its first lines. A console that answered nothing for as long as `xgaze-run` waits
  before answering for it is `console_silent`, once it answers again (one unbroken silence only: XY-076). What else `state` warns of is in the files already, or cannot be:
  [the list](#what-state-warns-of-and-where-the-files-have-it).

## What wl-xcon does, whatever the fault

| When | What |
|---|---|
| **In a trial** | Its own lost-signal rule, and nothing else. Nothing from here ends a trial or keeps one going |
| **Between trials** | No trial starts while samples do not come, or come with another run number than the last good one and have not settled. It waits, by itself, and goes on by itself |
| **At the first central fixation after another run number** | The drift is checked as after a blink of the calibration: more than its limit warns, and a person decides |
| **`stopped`** | It stays paused, says why on the console, and waits for a person |

## Each fault

"Sent" is what comes on the cable meanwhile. Seconds are settings (below), as they are if left out. `warnings` in `state` always has it in words.

| Fault | Sent meanwhile | What happens here | What is true after |
|---|---|---|---|
| **The tracker was killed, or crashed** | Nothing | Another is started, at once the first time | `restarts` one higher, `reason` "it was killed (signal 9)". Another run number. The settings and their number, what waits for `apply`, automatic, the session and the lamp's level are as they were. The session goes on in a recording of its own, the next number; the one before keeps `closed: null` and lacks its last 0.3 s |
| **It stands still** | Nothing | With no sample for 1 s, though it lives, it is told to end, after 2 s more it is ended at once, and another is started | As above, "it stood still: no sample for 1 s" |
| **It cannot be ended**: a drive it waits for stands still | Nothing | No other is started. `running` is "stopped" and says so | Once the drive answers, it ends, and another is started by itself |
| **A fourth stop within 10 minutes** | Nothing | None is started. `running` is "stopped" | A person asks for `restart`. Then it has its three again, and the session goes on |
| **One camera is gone** | A sample every pulse: that eye "no image" without a number, the other as good as before, flag bit 0 off | `camera_lost` in the files | The eye comes back with a `restart`, which wl-xcon asks for **between two trials**. If the camera still cannot be opened, the other eye goes on alone |
| **Both cameras are gone** | Nothing | As one that stands still. Started again, it goes on with the cameras there are; with none, it counts as another stop | Their return needs a `restart` by a person if it came to "stopped" |
| **Both cameras give no images, and are there** | Nothing | Started again once; then it waits, "restarting", and burns no further restart | Their first image is the first sample |
| **Images are dropped** | The eye "no image" or "late" at those pulses, without a number; a pulse with neither eye has no sample, and the next one's `gap` counts it | Above 1% in 10 s `warnings` says so; `images_dropped` in the files | |
| **An image comes incomplete**: its camera says so | That eye "no image" at that pulse, without a number, as for one that never came; a pulse with neither eye has no sample, and the next one's `gap` counts it | Nothing is found on it, and nothing of it is kept. It is counted apart: `images_incomplete` in `state`, and "incomplete" on the last line of `xgaze-track`. No warning of its own: it counts in `images_dropped` as one that did not come. In the files its row says that no image of that eye came | The next whole image is on its own pulse. A camera that gives nothing else holds up no change and no recording's end |
| **The two cameras are out of step** | Every sample, each eye as good as before; **flag bit 0 off**, so no vergence; the time is the one of arrival, bit 2 | `cameras_apart` in the files | Off from the first pulse whose two exposures differ by more than both errors and 20 µs, until they are seen together as sharply as that. Each needs the two cameras' clocks to be known well, which takes seconds, **and only where the cameras' files state `image_delay_ms`**. Also off, for the rest of the count, when one camera's count started on a later trigger than the other's (a first trigger it missed, XY-092): over the first 32 images of a count, each camera's quickest arrival after its exposure at its pulse's place is taken, and two cameras with the same file whose quickest differ by a whole number of periods, within a quarter, started apart. Cameras with different files are not compared this way; the eye box's counts would say it of any (XY-003) |
| **The link is cut** | Samples that nobody gets | Nothing: it goes on, and records | The same run number; the pulse count says how many were missed. The files have them all |
| **wl-xcon is gone** | The same | The same. The session stays open | |
| **The lamp is off or dim** | Samples, with P4 lost more often; "P1 lost" without light | Below 0.7 of what P1's brightness was in the first 10 s, `warnings` says so; `lamp_dim` in the files. Once said, it is held while P1 stays below 0.75, 0.7 and a dead band of 0.05 that the console may change (`warn`, XY-072), and through a restart. `fault_over` when P1 is back at 0.75 or above, is found in fewer than a quarter of the images, or the camera is lost ([every end](control.md#the-lamps-warning-warn)). **Nothing turns it up** | A person looks at the lamp. Its level set again begins the comparison anew |
| **The drive fills** | Every sample | Warned at 1 h; at 10 min full video becomes condensed, then video stops, then patches. Measurements never. Each step is an event | [The steps](xeyes-files.md#eventsjsonl-and-settingsjsonl) |
| **The drive stands still or is gone** | Every sample | Said after 5 s. What cannot be written is counted | If the tracker is started again meanwhile, the session is **not recorded**, `warnings` says so, and it is tried again every 5 s |
| **The lab's storage is gone** | Every sample | Files stay and wait; `waiting_for_nas` | |
| **A setting that makes no sense** | Every sample | Refused by name, and nothing is changed | If lost samples double after a change, the settings from before are offered; a person takes them |
| **The rig's clock is silent** | Every sample; after 2 s flag bit 1 off | `warnings` | [The time messages](time-messages.md) |
| **`xgaze-run` itself is gone** | Nothing: the tracker ends, in order, for nobody could ask it anything or start it again | | Whoever starts programs with the PC starts it again. It knows nothing of the session: `open` it again, and it gets the next number |

## `state` in the three cases

`running`, `reason` and `restarts` are always there.

| `running` | Who answers | What else |
|---|---|---|
| "running" | The tracker | [Everything](control.md#state). `reason` is why it was last started again, empty if never |
| "restarting" | `xgaze-run`; and the tracker, until its first sample | From `xgaze-run`: `run` null, `newest_pulse` and `newest_age_ms` of the last sample there was, `recording` null, `warnings`. **The other names are not there** |
| "stopped" | `xgaze-run` | The same |

**"running" is the tracker's own word, and can be up to 1 s old in effect:** a program that has just frozen is found out by its missing samples. So
wl-xcon starts no trial on this word alone, but on samples that come.

A tracker that gives samples and does not answer its console is not restarted. After 5 s `xgaze-run` answers for it, and says so. Once the
tracker's console answers again, its recording has `console_silent`: how long, and from which pulse.

## What `state` warns of, and where the files have it

| Warning | In the files |
|---|---|
| A camera gone, images dropped, the lamp dim or off, the cameras out of step | `camera_lost`, `images_dropped`, `lamp_dim`, `cameras_apart`, and `fault_over`: at each look and each `state` |
| What a restart could not take up: the settings, the lamp's level, the lamp warning's band; a band of the settings' file that was narrowed | `not_taken_up`, at the start of every recording while it is shown |
| An eye's P1 no longer fills the camera's range, and is still measured | No event: version 1 has none. The rows have what it is judged from: `found_p1_height` |
| The image is getting softer: P1 or P4 has gone half of the way from its width in the session's first seconds to its limit | No event: version 1 has none. The rows have the widths: `found_p1_sigma_px`, `found_p4_sigma_px` |
| The eye has moved 0.5 mm or more in the image, gaze taken out: the head slipped or the camera moved | No event: version 1 has none. The rows have the positions of P1 and the pupil |
| Two spots look alike and nothing tells which is P1: there is no signal until one is gone | No event: version 1 has none. The rows say that P1 was lost, not why |
| The one reflection in view is less than half as bright as P1 was when last followed: there is no signal until it is brighter or the tracker is restarted (XY-124) | No event: version 1 has none. The rows say that P1 was lost, not why |
| Lost samples doubled since a change; the settings from before are offered | `worse_since_change`, when it comes and at the start of every recording while it stands |
| The rig's clock not asked, not answering, or not trusted | Every row's `sample_flags`, bit for bit ([the time messages](time-messages.md)) |
| Images that came incomplete: no warning, but `images_incomplete` | No event: version 1 has none (XY-138). The row has `came` 0 for that eye, as for an image that never came |
| No sample has come yet | No row: nothing came to be written |
| Only condensed video, no video, or only measurements kept; little room left | `condensed`, `video_stopped`, `patches_stopped`, `space_low` |
| Cannot write, and how much could not be written | `cannot_write`, `writing_again`, and the `*_lost` lines with their counts |
| The drive that video goes to does not answer, or its folder is gone | Only as the recorder meets it (`cannot_write`, `*_lost`): it is the drive the files are on. **Not recorded as shown** |
| What a restart goes on with could not be kept: too long | **Not recorded.** It is kept in 64 KiB, and the texts that commands take are short: no way was found to make it longer, and so no test that could show it recorded |
| The session is not recorded since the restart | No recording is open to hold it. The next one begins with `restarted` |
| The tracker has not answered for 5 s (`xgaze-run` answers `state` in its place) | `console_silent` once the tracker's console answers again: `value`, how many seconds it answered nothing; `pulse`, the newest as that began. Only a silence of at least `--answer-within`'s 5 s, the one constant both programs use. **An `xgaze-run` started with another `--answer-within` warns after that; the tracker still records from 5 s** (XY-075). **Only one unbroken silence is recorded, and xgaze-run warns of one request's wait:** a wait split across turns of the console's loop is shown and not recorded, such as a `tick` that stalls 3.9 s followed by an answer that takes 1.5 s, or a backlog of requests from two consoles (XY-076). Whether anybody asked, and was answered by `xgaze-run`, the line does not say |

## `restart`

`{"do": "restart", "who": …}`, answered by `xgaze-run`:

- **"stopped"**: starts the tracker after all. Its faults are forgotten.
- **"running"**: ends it in order, with its files closed, and starts another. For a lost camera, **between two trials only**: there are no samples for about as
  long as a start takes. It counts as no fault, and forgets none.
- **"restarting"**, waiting for its turn: starts it now.
- Refused while one is being ended, and by an `xgaze-track` that runs by itself.

A command that the tracker had not answered when it stopped is refused, and says that it **may have been done**: ask `state`. While there is no tracker,
`close` still works, and the session is then not gone on with; every other command is refused. **`close` with `over` writes wl-xcon's word that the
session is over** into the session's folder (`session_over.json`, `xeyes-files.md`), so that its `DONE` can still be written: `xgaze-run` opens no file
itself, and has `xgaze-track --session-over` do it, answering once that has ended, or refusing after `--answer-within` if the drive stands still. Refused,
the session is not gone on with all the same, and `close` with `over` asked again tries again.

## What a restart loses

Suggestions that nobody had accepted; `last_changes`, `last_recording` and the counts in `state`, which begin anew; the last 0.3 s of measurements, and up to a
second of video. If a level had just been asked of the lamp and not been answered, its level is not known: **it is then set to 0, and `warnings` says so.**
The same if the list does not have its level any more, as 80 and 88 since 2026-12-25.
Otherwise it is set to the level that it had, never to another. If the lamp does not take what it is asked, `warnings` says that **its level is not known** and that it may
still be on. Each of these is said until a person sets a level, through further restarts too.

## The settings of `xgaze-run`

`xgaze-run [options] -- what xgaze-track takes`, with `--control` among them: that is where it listens itself.

| Option | If left out | |
|---|---|---|
| `--still` | 1 s | Without a sample for longer, after the first, the tracker stands still |
| `--start-within` | 10 s | Before its first sample: without a sign of life for longer |
| `--end-within` | 2 s | For one that stands still to end in order |
| `--close-within` | 30 s | For one that a person ends, or wl-xcon |
| `--restarts`, `--within` | 3, 10 min | So many by itself, in so long |
| `--again-after` | 1 s | What the second start waits. The third waits twice that, the first not at all |
| `--answer-within` | 5 s | For an answer |

`lamp_dim_part`, 0.7, is in the settings' file, and so is `lamp_dim_band`, 0.05, which the console's `warn` changes ([the lamp's warning](control.md#the-lamps-warning-warn)). **The cameras' trigger runs as long as the tracker does:** turned off for longer than 1 s, it looks like a
tracker that stands still, and costs one restart each time.

Start `xgaze-run` with the PC, by whatever starts its programs, and have that start it again should it ever end.
