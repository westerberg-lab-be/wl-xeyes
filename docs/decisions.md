# The PI's decisions

What the PI decided about this eye tracker, all on 2026-12-12 unless dated, in fifteen rounds of
questions and one approval. Quoted words are the PI's. **A later round overrides an earlier one:**
where that happened, only the standing decision is listed, with what it replaced. The design cites
the rounds as *Notes*.

A new decision is added here in the commit that acts on it, with its date.

## What it is
| Decision | Round |
|---|---|
| "Ours first, OpenIris as backup" | 0 |
| Why: one console for everything; a faster, timed signal; better data; freedom to change it | 0 |
| It must serve all four hard uses: changing the screen mid-saccade, tiny movements in fixation, alignment of the two eyes, ordinary gaze windows | 1 |
| Its own Linux PC, with a direct cable to the task PC | 1 |
| Head-fixed macaques and people. People get a separate rig: own mount and chin rest, same software, same parts where possible | 2, 5 |
| wl-xeyes does everything for the eye, its cameras included. The behavior-camera package keeps the behavior cameras only and is renamed wl-xcamacq | 7 |
| Name: wl-xgaze, since 2026-12-23. It was wl-xeyes (round 6), as in the rounds below and the dated documents. What a session's files say (the folder `xeyes`, the formats `xeyes-…`, `system: xeyes`) becomes `xgaze` with version 2 of the files, before the first real session; version 1 stays frozen as it is | 6; 2026-12-23 |
| Open code, documented and validated well enough to publish | 6 |
| The layer shared with the behavior cameras, `xcore`, is cut out of this repository and stays in it; the restart program moves unchanged and stays welfare item 1: "Approve, split too" (wl-xspectator's `docs/decisions.md`, 2026-12-19) | 2026-12-19 |
| That cut does not wait for the restart fix XY-076: "Merge now", since what the fix will change did not move. *Replaces "Wait for XY-076" (2026-12-19)* | 2026-12-24 |
| Built in parallel with the lab's other work. On a real animal, training at least, in spring 2027 | 7, 10 |

## Signal
| Decision | Round |
|---|---|
| "1000 per second if possible, 500 if not", chosen per session; calibrate at the speed recorded | 1, 8 |
| Noise: "match or outperform published system" | 6 |
| Trusted over the whole screen if possible; failing that, fine to 10° and coarse to 20°. Every sample says which method it came from | 2 |
| Past 10° the coarse signal decides big things only, and is marked. Holds and small movements use the precise signal only | 4 |
| Also measured: pupil size in mm, blinks, lid position. Torsion later; it is the only thing that can wait until after the first version | 2, 6 |
| Mid-saccade changes start on saccade onset by speed, or on gaze crossing a line, chosen per task | 2 |
| Two saccade rules, a sure one and a fast one, chosen per task. False starts are counted and shown. Answers are always scored by the sure rule | 4 |
| Wait 50 ms before scoring an answer; if a blink follows, the trial is a blink. Screen changes are not delayed. It is a console setting | 4 |
| One eye alone is an option, for true alignment. Normal days use both eyes | 6 |
| A voltage copy: "yes, if it is not a lot of work. but it is low priority" | 5 |

## When a sample is good (welfare item 3, and item 2's warning)
| Decision | Date |
|---|---|
| **Approved as built:** the fine signal is kept under an upper lid at rest while P1 and P4 are clearly seen; a lid that falls fast, covers the pupil's middle or is within 0.15 mm of P4 is still a blink (the blink wait and XY-110) | 2026-12-23 |
| **Approved as built:** samples in fast eye movements count (A1); a P1 without full pixels is used if it is where P1 just was or has its own P4 (A2); a P4 of two peaks is refused (A7); after a blink or a loss of 10 ms one more image must agree (A8). Asked with its risk named: a wrong spot taken for a hidden P1 (XY-123) | 2026-12-23 |
| **No signal with two spots that could both be P1 (A3):** "confirm, note for later as a potential place to improve/adjust" (XY-135) | 2026-12-23 |
| **While images keep coming 10 ms or more apart, no signal is given:** "Give no eye position". Asked because A8 had been told as one image more for every loss, and that holds only if the next image comes less than 10 ms later. Such gaps mean that something is wrong with the rig. The program stays as it was approved | 2026-12-24 |

These were tried on simulated eyes only. An animal's first hour of video is still to be checked (XY-008).

## Light, lamp and positions
| Decision | Round |
|---|---|
| "850, and move the behavior cameras": the eye lamp is 850 nm, and the behavior cameras, lamps and filters go to 940 nm | 8 |
| One lamp, below the screen: "let's build for one light and we can try maybe adding a second later". *Replaces a second lamp above the screen (8)* | 14 |
| The working light level may go up to ".9 the human limit". It stays a welfare item, with a meter reading before any animal. *The arithmetic gives 0.88: the design, §3.2* | 14 |
| The red glow: "Hide them where we can", with the lamp at one level all session | 9 |
| The "lamp looks dim" warning gets a dead band, so that it stops going on and off while the reading hovers at the line: "Yes, small dead band". Its width is a console setting (XY-072). It changes the warning only, never the lamp | 2026-12-16 |
| Motors: sideways and focus, if cheap; else focus only. Power is cut while recording. *The cheaper way was found* | 5, 9 |
| One tracker, two fixed keyed positions (direct view, stereoscope). Settings are saved per position; recalibrate after each swap | 10 |
| Background brightness varies a lot. Test the whole range; the console warns when a task's targets reach past what that brightness allows | 10 |

## Cameras
| Decision | Round |
|---|---|
| **The eye cameras are a Teledyne Blackfly S pair, BFS-U3-04S2M-CS, at 500 images a second** (2026-12-19). A 1000/s pair's cost and fans ruled it out. Not ordered. *Replaces "i dont want to commit yet" (15) and the fast pair with a Blackfly pair beside it (12)* | 2026-12-19 |
| Each camera leaves the booth on fiber, through one Newnex FireNEX-5000H+: "Newnex extender". Its booth unit runs on 12 to 24 V, the camera on 12 V at its GPIO plug | 2026-12-19 |
| **No camera is chosen:** "cameras, i dont want to commit yet." *Replaces "Buy two now" (12) and "baumer is our standard at the moment" (13)* | 15 |
| A Blackfly pair beside the fast one, as the live backup and for the same-video comparison. wl-xeyes must read Blackfly video too. Not ordered | 12 |
| The PI buys. Agents never order | 12 |

## Recording
| Decision | Round |
|---|---|
| "we will compress data after the session and store on nas. have a switch for saving full vs condensed data". *Replaces a disk group on the tracker PC (14)* | 15 |
| Every full picture is kept until the tracker passes; then a few minutes a session plus every blink and every lost stretch | 3, 14 |
| Plan for 4 hours of recording a day: "Not sure yet" | 14 |
| Eye video: the rig keeps every 4th picture during a session, and makes the small permanent copy after it. The tracker's share of the lab's storage design: go ahead | 2026-12-25 |
| The eye measurements are sent first, the video later | 2026-12-25 |
| Each recording ends with 30 seconds in full. *Replaces 2 minutes at the end* | 2026-12-25 |
| The roughly three full-quality sessions an animal also keep every 4th image unchanged, for the whole session: "Yes, keep them". About 0.8 TB an hour beyond the gapless originals, for both eyes, before packing; the 4th files as a whole are 1.03. Chosen before the rig clears the session, or not at all | 2026-12-25 |
| By calculation that takes an 8 TB drive an eye, instead of 4 TB, and about 26 GB of memory. How long making the copies takes is measured before anything is bought | 2026-12-25 |
| The live trace never changes. An improved re-read is a separate, versioned file, and each analysis says which it used | 11 |

## Settings and the console
| Decision | Round |
|---|---|
| The rig suggests settings and a person accepts them, saved per animal. A switch turns on automatic adjustment. Every change is shown and logged with its time and values | 4 |
| Settings may change mid-session. They act from the next trial, are logged, and the console suggests rechecking the calibration | 11 |
| Small pictures of both eyes are always on the console, with the found pupil and reflections drawn on and a count of lost samples; click to enlarge | 10 |
| Each day's noise and lost samples are compared with that animal's past days. A model eye can be checked daily or as needed, with its history | 11 |
| If the tracker stops mid-session: pause between trials, restart it, carry on; the next fixation checks drift and warns. The built version comes back for welfare approval | 5 |

## Passing
| Decision | Round |
|---|---|
| Training may start once it passes on a model eye. Data to be analyzed only after the comparison with OpenIris passes | 3 |
| Four tests: at least as steady on the same video; no constant offset; at least as many usable samples with the eye open; blinks judged from the images. The numbers are in the design, §8 | 3, 14 |
| One animal is enough: "Yes, but one animal is enough" | 14 |
| If ours isn't ready: "I'll judge at the time" | 3 |

## Approval
The design was approved on 2026-12-12: "Approve it". That covers creating this public repository, the
plan, and building what needs no hardware. It orders nothing. Four items still go to the PI's welfare
review before any animal (the design, §7).
