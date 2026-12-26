# Pitfalls

Failures this package is designed against, and lessons that cost something to learn. One entry each:
what goes wrong, then what we do. Add one when a lesson would cost the next session something.

## In the images
- **P1. Every blink gives a P4.** The published method has no rule for "there is no P4": it takes the
  brightest small thing left. On the published system's own recording a P4 is reported through every
  blink (wl-xcon's spike, §7b.3). *We:* validity is its own piece, and a refused position is never
  sent as a position.
- **P2. Thresholding a small spot steps between pixels.** P4 is about 1 pixel wide at 30 µm per
  pixel. *We:* fit a shape, and test at positions between pixels, not only on them.
- **P3. A glint on a lid or tear looks like P1.** With one lamp there is no second P1 to check
  against. *We:* width, roundness and reach tests, simulated glints, and the first hour of real video
  labeled by hand.
- **P4. A half-closed lid still shows a round dark patch.** The published method is fooled by half
  blinks (spike §7.5). *We:* blink marks come from the lids and the pupil's covered edge.
- **P14. A small spot's brightest pixel depends on where it sits.** At 30 µm per pixel the same P4 is up to
  1.23 times brighter centered on a pixel than on a corner. *We:* `p4_snr` always means the brightest
  pixel of the picture at hand, so at one `p4_snr` the light differs a little from place to place.
- **P16. The pupil moves without the eye.** Its center shifts as it changes size, about 0.6° of gaze for 1 mm in an
  average person and 1.4° in the worst of ten. *We:* coarse is marked coarse, its shift is set at the moment fine
  goes, and a hold is judged on it, where fine is missing, in a window widened by that eye's coarse noise, past 10° too, where small drifts may go unnoticed (`docs/contracts/joining.md`). The joining reference takes the shift out once it is told the pupil's size, which wl-xcon does not do yet (XY-118).
- **P18. An uneven iris moves the pupil's edge.** On simulated eyes the iris's own pattern, not the camera's noise,
  sets how well the pupil's center is placed: about 0.06 pixel against 0.01, and at worst 0.16. Averaging more images
  does not help, since the pattern moves with the eye. *We:* the precise signal has no pupil in it.
- **P19. What shines on a lid spoils the measuring of that lid.** A wide glint is brighter than the skin in the whole strip
  the lid is looked for in, so the lid is put past the glint, and the glint then passes as P1. *We:* a spot is tested
  against the lid to each side of it.
- **P20. Near P1 there is no P4.** Where the eye looks so that the two lie within 0.4 mm, about 3° around one place in the
  simulated person's gaze (5° right, 10° down), the precise signal is gone for as long as it looks there. *We:* P4
  lost, coarse kept. Where that place is depends on lamp, camera and animal, so calibration must show it. Through the whole program
  (2026-12-12) it runs from about 3 to 9° right and from 8 to 14° down: an answer to an object there is lost signal, and
  wl-xcon ends that trial.
- **P45. The pixels kept around P4 cannot say that there is no P4.** They were cut out where it was found or expected, so a P4 elsewhere, or a lid over
  the pupil, is not in them. *We:* what is read again from patches and not found there is marked "not read again" (8), never "P4 lost" (3), unless a weak spot was
  found and refused.

## In the arithmetic
- **P5. A pixel is not a fixed number of arcminutes.** One of the camera studies took 7 arcmin per
  pixel, true at 16-17 µm per pixel, for a camera at 30 µm, where it is 12.5 sideways and 15.3 up-down.
  Its precision was 1.8 times too good. *We:* every conversion carries its µm per pixel and the
  camera's angle.
- **P6. "Within 0.02 pixel" cannot be asked of a dim spot.** At P4 24 times the noise, no method can do
  better than about 0.037 pixel on one image, or 0.045 once P4's own photon noise counts. *We:* judge the
  finder against the best possible fit at each brightness, photon noise included, not one number.
- **P7. Noise needs its bandwidth.** 1000 images/s carry twice the bandwidth of 500, so the same light
  looks noisier per sample. *We:* compare at the same bandwidth, or average down first.
- **P8. A maker's lowest noise and largest well are usually two modes.** 2.5 electrons printed beside
  a 100,000-electron well do not belong together. *We:* ask for both numbers in the same mode, at the
  rate we need.
- **P9. A color camera sees nothing at 850 nm.** It has an infrared-blocking filter. Order the mono.
- **P15. A cornea is not a ball.** It flattens toward its edge, so P1 falls off it sooner than the simple
  sum says: 76% of the screen against 83%. *We:* both numbers are written side by side, and an animal
  gives the real one.
- **P44. A trace whose numbers are too small looks quiet.** In pixels, and in degrees by one shared map, a program that gives 5% less for the same movement
  also jitters 5% less. *We:* when two programs' noise is compared, both are first brought to one scale by the looks at the dots (`wl_xgaze/compare.py`).

## In time
- **P10. The middle of the exposure, not the arrival.** *We:* every sample carries mid-exposure time
  and its error. Arrival time is labeled arrival time.
- **P11. Sample counts are durations in disguise.** Rules set as "8 samples" at 500/s mean half the
  time at 1000/s. *We:* durations are in ms everywhere here, and the neighbors are asked to follow.
- **P12. A laptop's speed is not a rig's.** *We:* each measurement record names its machine.
- **P17. A few scattered misses can cost most of the signal.** Each P4 missed means 50 ms on coarse, so at 1000/s misses
  in 1% of images leave 40% of samples coarse. *We:* count the samples on coarse, not only the misses.

- **P21. A pulse that both cameras share is still counted twice.** Each camera counts its own images, so one slip of one
  counter looks like a count that started over, and pairing by count then joins nothing. *We:* the first count to fall
  starts a new run; the other eye is left out for 64 images, then believed again, which no true restart needs.
- **P22. A clock's error cannot be read off how quickly the answers came.** A cable with one way always 2 ms slower looks as steady as a
  good one, and the offset is 1 ms wrong. *We:* the stated error is what causality alone proves, and is tested with one way slower.
- **P23. An old answer vouches for a clock that has since been set.** The best of 10 s of answers may be 9 s old. *We:* the error rests
  on one answer of the last second, and any two that cannot both be true drop everything.
- **P24. How long an image takes to arrive cannot be learned from arrivals,** only how much longer than the quickest. *We:* it is
  measured on the bench and stated in the camera's file. Without it every sample says "arrival time".
- **P25. The monotonic clock is not steady.** It cannot be set, but a time service changes its rate. *We:* ask for a slow one
  (`docs/asks/wl-stack.md`), and count every answer that disagrees. On a Mac, Python's `time.monotonic` and C++'s `steady_clock` are two
  different clocks: a test that compares them needs `CLOCK_MONOTONIC_RAW`.

- **P26. After a silence, one camera's next image is far ahead of the other eye.** In step it is read at once, 2 s before
  the other eye gets there, and a recorder that follows the newest pulse has by then written those rows as "no image". *We:* an
  image far ahead waits until the rows get near it, or something else is there too.
- **P27. A pulse does not name an image.** When the pulse count starts over the same pulses come again. *We:* the files pair a pulse
  with how often the count had started over (`restarts`), and an image with its camera's frame number or time. **Not with the
  run number:** that changes in mid-count too, when the rig's clock turns out to be another.

- **P30. A pupil's edge is met less exactly beside its middle.** There it runs steeply through the columns a lid is looked for in, so the dark seems to end
  early, and P1 beside a small pupil's side was taken for a glint on a lid and lost (a 3 mm pupil, looking 10° aside: 143 of 1080 simulated images, 23 since). *We:* what counts as
  "a lid cut the pupil short" grows toward the side, in both finders.

- **P46. A simulated image that comes before its light is in.** The simulated cameras said their images were there as each exposure began, a
  negative delay after its end, so every golden middle was 0.475 ms after its image's arrival, and no test asked. *We:* an image comes the moment its
  exposure ends, a negative `image_delay` is refused, and `files.check()` names a row whose middle is after its arrival.
- **P49. An arrival and a middle are two clocks.** An image comes half an exposure and the camera's delay after its exposure's middle, 1.7 ms
  at 1000/s with a delay of 1.2 ms, so a sample with its middle after one with its arrival seemed earlier, and its time stood still: joining
  refuses it. The tests ran at 200/s with no delay, where a period is longer than the gap, and could not see it (whole-build review,
  2026-12-13). *We:* the time between two samples of different kinds is counted by their arrivals, every time moves on by at least 1 ns, and
  `TrackerTime` runs at 1000/s with a 1.2 ms delay too.

## In the console
- **P31. A test of suggested settings that needs no suggestion.** The starting settings already measured most simulated eyes, so the first ten passed with
  nothing suggested. *We:* each of the ten has its P4 where the starting settings do not look, and the test prints how many were measured before.
- **P32. Two changes at once undo each other's proof.** A look that began before a change would have suggested settings for what is gone, or covered the
  offer to go back. *We:* a change ends the look under way, and one change at a time waits for its pulse.
- **P33. ZeroMQ drops a message over its size limit by ending the connection, without a word.** *We:* the limit is 1 MiB, and anything over 64 KiB is
  read and answered with its reason.

## In the files
- **P28. A number without its mark gets used.** *We:* `fine_*` and `coarse_*` are numbers only where the mark is good, and what was
  refused is in columns of its own, named so. And no column has a name that numpy's arrays use: `rows.flags` would be
  numpy's own, without an error.
- **P29. `jsonl` and fixed rows are cut in the middle when a program is killed.** *We:* a reader takes whole ones and `check()`
  says how many bytes are left over. After a full disk the same row is finished, not begun again, or every later one would be shifted.

- **P47. Whatever the session alone could see is gone by the next day.** Which camera, set how, how warm, which lens and focus, which eye
  had the filter: a file of settings says what should have been, and nobody can say afterward what was. *We:* the recording asks the
  hardware itself and writes its answer, null where it says nothing, never a copy of the settings; and an id for the optics that
  changes with any of them, in every sample.
- **P48. Video kept only where the tracker saw trouble cannot show the trouble it missed.** A P4 found in the wrong place, believed and smooth,
  leaves no image behind in condensed video, so nobody can look. *We:* condensed also keeps images that the clock and the pulse count alone
  choose, the same for both eyes: one each 100 ms and 2 s of every minute, and the events say which are which.
- **P59. A program that deletes took "I could not look" for "nothing is there".** `xgaze-copy` first looked for another version of the files only where a
  folder opened: a link, a folder without the right to read it, a mistyped `--session` and the lab's own half copy were all passed over, and the other
  recordings went by this version's rules. *We:* only "it is not there" lets it go on. Whatever else keeps it from looking stops the whole session before the first
  byte, and it looks again just before something rests on what it read. **Another version and a damaged file have different ways out** (the newer program; a
  folder set aside), so each refusal says its own. **The first repair left the same hole one folder further down** (`video/`, and the lab's folders), and called a file
  that could not be opened "damaged": advice to set aside a whole copy. Each open now has its reason looked at, and what could not be read is to be made readable, nothing else.

## On the drives
- **P35. A storage that is not mounted is an empty folder with the right name.** A copy into it lands on the same PC, checks out, and the
  original goes. *We:* the lab's storage carries a mark, made once by a person while it is mounted (`xgaze-copy --mark`), and the mark and the folder
  are looked at again before each removal.
- **P36. A copy read back at once comes from this PC's memory,** whatever became of it on the way. *We:* it is synced, let go of, and then
  read. What a storage's own memory holds cannot be let go from here.
- **P37. `closed: null` does not mean open.** A killed program leaves it behind for good. *We:* "open" is a lock that the system lets go with
  the program. It is taken before the first file is written, or there is a moment in which a session looks abandoned.
- **P38. A write that returns at once has gone to memory.** Hours at 0.99 GB/s fill what the system allows, and then every writer waits for
  the drive at once. *We:* a second of images is held for that, and what does not fit is counted. Whether a second is enough, only the 8-hour run on
  the real drives says (XY-028).
- **P39. Asking a drive how much room it has can take for ever.** One that stands still answers nobody, and an answer to the console, an `open`
  or the end of a recording then waits with it. *We:* only threads of their own look at drives. Whoever needs the number takes the last one, and
  is told since when none came.

## When something stops
- **P40. A watcher dies of what killed the watched.** A full memory, a drive that stands still, a terminal that is gone. *We:* `xgaze-run` has no camera, opens no
  file, asks no drive, and writes a line only where it would not wait; the tracker has a process group of its own; what must outlive it is in memory that both share.
- **P41. "Ended" is not "gone".** A program told to end may still hold its cameras: a drive that stands still keeps it for ever, and not even the system can end it.
  *We:* another is started only after the system has said that this one is gone, and each tracker holds a lock on its cameras' names besides.
- **P42. A program that answers may be the one that stands still.** The thread that answers is not the one that measures. *We:* only the samples count.
- **P43. A start that fails leaves something each time.** A session that began its recording before its cameras were open would have left an empty one for each try.
  *We:* after a restart the cameras come first.

## In the repository
- **P13. A benchmark that looks like a claim.** Every speed in the design is a TARGET until a script
  in `tools/` has a record under `docs/measurements/`.
- **P34. Raising CMake's floor changes how everything is built.** From 3.28 on C++20 sources are searched for modules, and clang then needs
  `clang-scan-deps`, which Ubuntu's `clang` does not bring: g++ built and clang++ did not. *We:* the search is off, and every change of the floor is
  built in an Ubuntu container with both compilers before a push.
- **P50. g++ warns of a designated initializer that leaves members out, where the Mac's clang did not.** `-Wmissing-field-initializers` (in `-Wextra`)
  fires on `T{.a = 1}` when `T` has a member without a default of its own, and `-Werror` makes it an error. Built only with clang on a Mac, the
  suite never saw it; the first Linux CI did. *We:* every member of a struct that is built by designation has its own default (`{}`), and a
  change is built with both compilers in an Ubuntu container before a push.
- **P51. libstdc++'s `deque` allocates where libc++'s does not.** It takes a new block every few `push_back`s, and libc++ keeps a spare one: a
  count of allocations that was exact on a Mac was off on Linux, in the test's own helper and not in the code it measured. *We:* a helper that
  sits inside a counted stretch holds its things in a `list`, or in room taken before the count begins.
- **P52. (No longer applies, 2026-12-20: the lab runs Python 3.13 only, so 3.11 is gone.) An f-string that Python 3.12 takes, 3.11 refuses.** From 3.12 (PEP 701) an f-string's braces may hold a backslash or the same quote
  as the string; before, that is a `SyntaxError` at import, so the whole module is gone, not one test. CI ran 3.11. *We:* no backslash and no
  reused quote inside braces: the value goes into a name first.
- **P53. On GitHub's runners the clock is synchronized; on a Mac it is unknown, and in Docker's Linux on one, not synchronized.**
  The lab's time and its error are this PC's own even under a stepped test clock. A test that took an unknown error for granted passed on
  the Mac and in the Ubuntu container, and failed on the first real runner. Docker Desktop's VM reports its clock not synchronized, and
  marks it so again each time it sets it. *We:* a test reads the recording's `lab_clock` lines and expects what they say. To try the
  synchronized side in a container, mark the VM's clock synchronized once a second (`adjtimex` with `ADJ_STATUS`, privileged) for the
  length of the run.
- **P54. The kernel keeps only so many unread samples, and Linux keeps far fewer than a Mac.** The tests' console read the samples' UDP
  socket only when a test asked, after up to a thousand. It asked for 4 MiB of buffer. A Mac grants that, and so does the Linux VM of the
  Docker used here (its `net.core.rmem_max` is 7.5 MB). A stock Ubuntu kernel, as on GitHub's runners, cuts it to 208 KiB: room for 186
  messages, and the rest were dropped. Two tests failed there with a missing pulse, and passed everywhere else. *We:* every sample
  receiver in the tests is `sessions.Listener`, which a thread of its own empties as they come. To see a stock kernel in that container,
  ask for 212992 bytes instead.
- **P55. What is let go only when the next one of its kind is written stays when none is.** Condensed video's files kept only for now
  were removed as each later image kept for now was written. A stretch kept for good near a loss, and then no video at all, wrote none:
  the files older than the session's last part held the drive to the session's end, and on a full drive the rows went without room
  beside them. At the end they were let go, and the rows waiting in memory went in: `test_the_disk_filling` found a row for every pulse
  in 12 of 155 runs on the Mac, and in Linux too (XY-070). Rarely, because its eyes are all good: only a row that had to be written
  before its sample came makes such a stretch.
  *We:* a cleanup is tied to what proves it due (here, any image's place in the session), not to the path that makes more of the same; a
  test for it makes the rarer sequence on purpose (`Recorder.condensed_lets_go_whatever_comes_after`).
- **P56. A drive's free space leaves out what is still on its way there.** Each space step was decided on `statvfs`'s free bytes. The
  patches, rows and images given but not yet written are not in them, and they went to the drive after the step all the same. On the
  disk-filling test's small drive, 10 s of rows (4.4 MB) are kept after `patches_stopped`, and up to 16 MB of patches waited in memory
  when it was decided. In 12 Linux runs on a drive slowed to 40 MB/s, 1.2 to 16 MB were owed at the patches' stop, and the rows went on
  for 1,388 to 5,172 more instead of about 10,000; the run that owed 16 MB never ended. On GitHub's runner the rows ended before the
  stop's own row (`assert (18800 < 18497)`).
  *We:* what waits in memory counts as taken (`Log::owed`, `Video::owed`, in `Work::space`), but not the images whose fate is not to
  be written; `Space.what_waits_to_be_written_counts_as_taken` holds both.
- **P57. A nearly full drive may refuse a large write whole, and take smaller ones after it.** With P56 fixed, patches stopped
  well before the drive was full, and `patches.bin` and the video kept so often stayed open, idle, to the session's end. On ext4
  the rows were then refused with 53 to 491 KB still free by `statvfs`, for 8 s and more, and once the program had ended the same
  drive took 28 KB more of rows and a new 64 KB file: in 7 of 139 Linux runs at full speed and 10 of 42 slowed. Closing the idle
  files took the slowed runs to 6 of 46, and that stays: ext4's documentation says "When the file is closed, the unused
  speculative allocations are of course freed" (docs.kernel.org/filesystems/ext4/allocators.html, as of 2026-12-19). But that
  was not what left the room (XY-081). Our measurement, in a Linux container (kernel 7.2) on the test's 120 MiB ext4 (`-m 0`):
  with nothing else on the drive, one `write` of 512 KiB or of 1 MiB was refused whole, nothing written, with 299,008 bytes free,
  and 4 KiB appends to the same open file then took all 299,008; a 64 KiB write went in. In a fill run left with 339,968 bytes,
  ext4's tracepoints showed the refused write take 83 blocks one at a time, the 84th refused (`ext4_ext_map_blocks` returned
  -28), and the 83 freed again with the failed write: the room. A loaded machine makes it: more rows wait, so each write is
  larger. 0 of 236 runs left more than one write and 2 blocks with the machine idle, 12 of 37 with 16 busy loops beside them, up
  to 512,000 bytes. Closing and opening the file again did not help (66483d2, reverted). We found no kernel documentation that
  says this. *We:* a file that takes nothing more is closed when that is known: `patches.bin` once the rows measured before the
  patches stopped are written (`Log::nothing_more`), and every video file once the video has stopped
  (`Recorder.what_takes_nothing_more_is_closed_at_once`). And what a log of whole items had refused goes again item by item until
  the drive refuses one, the first finishing an item that was cut (`Log::write_some`;
  `Log.a_refused_write_goes_again_row_by_row_to_the_last_of_the_room`). Lines (`events.jsonl`, `settings.jsonl`) have no size of
  their own and are left as before; video already writes one image's record at a time. `test_the_disk_filling` keeps its bound
  of one write and 2 blocks.
- **P58. A simulated late image moved its exposure with its arrival.** `tests/sessions.py` drew a late image with its camera's time half a period
  later too, since a paced file camera times arrivals by camera time, and the golden sessions carried it: a camera clock that stepped 1.5 and then
  0.5 periods. wl-xpreproc set the tolerances of its reader on those steps (its question (b), 2026-12-21), and once the tracker placed images by
  their camera's clock, each such step was a `trigger_unsure`. A triggered camera's exposure begins at the trigger whatever the image does after.
  *We:* `tests/sessions.draw` keeps every late image's exposure on its trigger, and a paced file camera takes its turns by the arrivals the
  file records (by camera time only where it records none), so a late image is late in arrival alone, played either way (2026-12-21). `tests/test_timepeer.py`'s pushed cameras exposed whenever the image before
  had been taken, 2 to 3 ms apart at a stated 1000/s, and read as missed triggers: they are triggered at 200/s now.
