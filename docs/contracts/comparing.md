# Ours against OpenIris: the four tests, and who hands over what

Until our tracker passes these tests, its data train animals and are not analyzed (the design's §8). `python -m wl_xgaze.compare report` works
them out and writes one page for people, `compare.html`, and the same as `compare.json`. This page says what each test does, and what each
person prepares. Ours, from the design's §8; nothing here comes from OpenIris, and its operator brings its results to **our** table.

Each test has three answers for each eye: **pass, fail, not enough**. "Not enough" is the answer for too little data, for two things that are not
alike, and for a pass that would rest on one person's word. Only a pass of all four in both eyes is a pass.

**Passing on one pair of cameras does not prove another pair,** nor another animal: the design asks for one session more in a second animal before its
data are trusted.

## The order of work

1. **Record** 3 sessions of 30 minutes or more in one animal at 500 images a second, with **full** video, and dots to look at.
2. **Write down, before anybody sees a result, when a sample of OpenIris counts as usable.** It goes in the head of its table.
3. `xgaze-retrack SESSION STORAGE` for each recording (`docs/contracts/improved.md`), then `compare table` and `compare images`, below.
4. OpenIris's operator runs it on the same video and hands over its table. Two people label the images.
5. `compare report`.

```sh
python -m wl_xgaze.compare table  --recording one XEYES STORAGE --recording two XEYES STORAGE ... --out ours.csv
python -m wl_xgaze.compare images --recording one XEYES STORAGE --recording two XEYES STORAGE ... --out images.csv
python -m wl_xgaze.compare report --ours ours.csv --theirs theirs.csv --labels first.csv second.csv --dots dots.csv --out FOLDER
```

The names (`one`, `two`) are the sessions' names in every file below. The command ends with 0 for a pass, 1 for any other answer and 2 if it could not be worked out.

**Whose video.** Ours records and OpenIris reads our video: every image then has its recording, pulse, camera time and barcode. The design's
other way, OpenIris recording and ours reading its video, gives images with none of those, and nothing here takes them; whether it is needed at
all is XY-012's to find out, and until then that way is dropped.

**An image's number** is its row's place in the recording, from 0, as `files.open(…).position()` gives it: pulses from the first, counted on
across a start-over of the pulse count, so a number is never used twice in a recording. `images.csv` (`session,eye,place,image,file`) gives it for each image of
each eye's video, in the video's order: `place` counts the images of that eye from 0 through all its files. A number of −1 is an image that
belongs to no sample: leave it out.

## What OpenIris's operator hands over

Somebody who does not write this package, as `CLEANROOM.md` asks. One CSV, one line for every image that OpenIris was given:

```
# program: OpenIris <its version>
# rate_hz: 500
# filter: none
# usable: <the rule written down in step 2, in words>
session,eye,image,fine_x,fine_y,fine_usable,coarse_x,coarse_y,coarse_usable,blink
one,left,0,-24.283,11.027,1,3.114,-8.201,1,0
one,left,1,nan,nan,0,3.120,-8.190,1,0
```

- `image` from `images.csv`. An image it dropped has no line. Two tables that are even one image apart are found out and not judged.
- `fine` is P1 − P4 and `coarse` pupil − P1, **in the camera's pixels**, x to the picture's right and y **down**, with no calibration and **no
  smoothing**. `filter` says `none`, or the noise test is not judged.
- `eye` is the animal's own left or right. `blink` is the program's own mark. It decides nothing.

## What the two people who label are given, and hand back

**Given:** the images alone, with their numbers, and the stretches to label. **Not given:** any result of either program, or each other's labels.

**The stretches are chosen by the clock before anybody looks** (say, the first 5 minutes of every 10), in every session, and never because something
happens in them. Enough of them that each eye has 200 blinks and 10 minutes open. Everything inside a stretch is labeled, the hard images above all.

**Handed back:** one CSV each. A row is a run of images, first and last included, with one of four words:

| Word | When |
|---|---|
| `open` | no lid over the pupil |
| `moving` | a lid over part of the pupil, not over its middle |
| `closed` | a lid over the pupil's middle |
| `unclear` | it cannot be told |

```
# labeler: A
# saw_programs: no
session,eye,first,last,state
one,left,0,4211,open
one,left,4212,4226,moving
one,left,4227,4288,closed
one,left,4289,4310,moving
```

**A blink** is a run of images that are not open with a covered pupil somewhere in it. One that never covers the pupil's middle is a half blink: counted
and shown, not judged.

**Where the two disagree,** the images count for neither side, and the page says how many and where. Then tests 3 and 4 are worked out twice more, by each
person's labels alone. A pass holds in all three; a fail holds where both agree and by at least one of them; anything else is "not enough".

**The dots:** `session,x_deg,y_deg,first,last`, one row each time the animal held its gaze on a dot: degrees right and up, and the first and last image of the hold,
after it arrived and before it left. At least 5 places, over at least 4° each way, each held 3 times in every session.

## Before any test

- Only images with the same number are compared. Those that one program lacks are counted and shown; more than 1% in a session, and nothing is judged.
- Both traces must move together: every minute is checked for a shift of up to half a second.
- Degrees come from one flat map per session and eye, fitted so that **OpenIris's** numbers fall on the dots, and used for both. If they miss the dots by more than 1°, nothing
  in degrees is judged.
- A table compared with itself, or two with the very same numbers, is refused or not judged.

## The four tests, in words

**1. Noise: while the animal holds its gaze, does our position jitter no more?** An eye does not move back and forth more than 200 times a second. What a trace does
there is the tracker's own jitter. We cut the holds into pieces of an eighth of a second in which both programs have every image, nobody saw a lid, and the eye made no
small movement, and measure in both traces, in the same pieces, how much they jitter between 200 and 250 times a second. It is given as the jitter from one image to the next in
arcmin, as Ressmeyer et al. (2026) give theirs, so 0.39 and 0.44 can be read beside it. A trace at 1000 images a second gives the same figure as at 500. Ours is first put on OpenIris's scale:
numbers that are 5% too small jitter 5% less and are no better. *Pass:* ours over theirs is at most 1.00, to two decimals, sideways and up and down, and the top of its 95% range at
most 1.05. *Not enough:* under 60 s of such pieces in a session, ours usable in less than half of the holds in which theirs is, or a jitter above 1 arcmin in either.

**2. Place: do both put the eye in the same place?** At each dot we take our place less theirs on the same images and the middle value of each look, then the middle of the looks. If
the difference grows evenly with distance, that is scale, and it may be 1%. What is left at a dot is the offset, and it may be 1 arcmin **at every dot of every session**. The differences as
measured, before scale is taken out, stand beside them. *Not enough:* a dot with fewer than 3 looks or 1 s, one where ours is usable in less than half of theirs, or a range that crosses the limit.

**3. Usable: while the eye is open, do we give a position at least as often?** Of the images that people call open, with gaze within 10° of straight ahead, the percentage with a
usable fine position. An image that a program lacks is one it could not use. Where gaze is in an image nobody can use is taken from the images around it, so losing an image does
not take it out of the count. *Pass:* ours is no lower. *Not enough:* under 10 minutes open, or more than 5% of the open images lost by both, since being equal shows nothing then.

**4. Blinks.** Of at least 200 blinks in each eye, we mark at least one image in 99%. Of the images with the pupil covered, we call at most 1% good, in either signal. And in 10 minutes of open
eye we report at most 1 blink that nobody saw; marks less than 50 ms apart are one.

**Beside them, not a test: how often the coarse signal stands in** (pitfall P17). After each image lost, wl-xcon uses coarse gaze until fine has been back 50 ms (`docs/contracts/joining.md`).
Losing every twentieth image leaves 95% usable and no fine gaze at all.

## The limits

`Limits` in `wl_xgaze/compare.py` holds each number, and the page lists them all, with whose they are: the design's, or ours. Ours only ever turn a pass into "not enough".
`--set NAME=NUMBER` uses another one; the page then says so before anything else, and that it decides nothing.
