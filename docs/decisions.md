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
| Past 10° the coarse signal decides big things only, and is marked. Holds and small movements use the precise signal only. *Replaced for holds, 2026-12-19 and 2026-12-25: where the precise signal is missing, a hold is judged on the coarse one in a widened window, past 10° too* | 4 |
| Also measured: pupil size in mm, blinks, lid position. Torsion later; it is the only thing that can wait until after the first version | 2, 6 |
| Mid-saccade changes start on saccade onset by speed, or on gaze crossing a line, chosen per task | 2 |
| Two saccade rules, a sure one and a fast one, chosen per task. False starts are counted and shown. Answers are always scored by the sure rule | 4 |
| **The fine signal in a saccade and for about 50 to 65 ms after it, while the lens still swings:** "Mark it, use coarse (Recommended)". "Everything is recorded, but the fine signal is marked as 'settling'. Until it ends, live gaze windows go by the coarse signal, which is less precise. Analyses can decide for themselves later." Not taken: a choice per task; using it as it is | 2026-12-25 |
| **A hold where only the coarse signal holds is judged.** Its window is widened by that eye's coarse noise, measured at calibration; it is shown on the console and recorded for each trial. Said when he approved the console's mock-ups (XY-084 in [the backlog](backlog.md)). wl-xcon confirmed on 2026-12-25 that it reads and builds it so whatever the reason that the fine signal is missing. *Replaces "holds use the precise signal only" (4)* | 2026-12-19 |
| **A hold while the fine signal settles** (as reported by wl-xcon, from its own dialog): "Yes, keep counting (Recommended)". It is the rule of the row above: after an eye movement the hold goes on counting on the coarse signal, in the window widened by that eye's coarse noise, and breaks if the eye clearly leaves it. If the two signals have never been good together, for example right after a restart, a coarse sample counts as missing, and the console says why. Other judgments of small movements were not asked about. What the two sessions agreed beside it, and did not show him, is in [the contract](contracts/joining.md#what-each-may-decide-the-pis-decisions-docsdecisionsmd) | 2026-12-25 |
| **A hold past 10°, where usually only the coarse signal is left:** "Yes, also far out (Recommended)". "One rule for the whole screen. Animals can be rewarded for holding gaze on far targets. The window there is wider, and each trial records how much of the hold relied on the coarse signal. Small drifts of the eye may go unnoticed there." Not taken: only within 10°; a choice per task. *Replaces, for holds, "past 10° the coarse signal decides big things only" (4)* | 2026-12-25 |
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
| The working light level may go up to ".9 the human limit". It stays a welfare item, with a meter reading before any animal. *The arithmetic gives 0.88: the design, §3.2.* *Replaced by 70 W/m² at most, 2026-12-24* | 14 |
| The red glow: "Hide them where we can", with the lamp at one level all session | 9 |
| The "lamp looks dim" warning gets a dead band, so that it stops going on and off while the reading hovers at the line: "Yes, small dead band". Its width is a console setting (XY-072). It changes the warning only, never the lamp | 2026-12-16 |
| **The eye lamp's ceiling is 70 W/m², as a design:** "Yes, 70 at most". All lamps share one allowance, and the behavior cameras' add up to 16. *Replaces levels up to 88 (2026-12-19)* | 2026-12-24 |
| Its levels are 0, 2, 3, 4, 6, 8, 10, 12, 15, 20, then steps of 5 to 70, and setup starts at 2: "Start at 2, fine steps". *Replaces steps of 5 from 20 (2026-12-19)* | 2026-12-24 |
| All lamps go dark after 60 s without contact with the eye box, and after 30 minutes of setup without a session; a person then confirms again that the head is fixed: "60 seconds and 30 minutes". Welfare item 2, seen again as built ([§6.3](superpowers/specs/2026-12-24-eye-box-basler-changes.md)) | 2026-12-24 |
| **The eye lamp with no animal there** (light meter, model eye, focusing): "Separate confirmation". A person confirms that no animal is in the booth; 30 minutes at most, dark after 60 s without contact, never for a session. Welfare item 2, seen again as built ([§6.3](superpowers/specs/2026-12-24-eye-box-basler-changes.md)) | 2026-12-25 |
| **The behavior cameras' lamps come on with a session, never before one:** "they can turn on as soon as an xcon session is opened". Welfare item 2 ([§5](superpowers/specs/2026-12-24-eye-box-basler-changes.md)) | 2026-12-25 |
| **They light in any open session, with a free head too:** "Any open session". The eye lamp still needs a head confirmed fixed. **First the PI is brought the light at the nearest place the eyes can reach, computed and measured; until the PI releases them they stay dark in every session.** Welfare item 2 ([§5](superpowers/specs/2026-12-24-eye-box-basler-changes.md)). *Replaces, for these lamps only, dark with a free head (2026-12-24)* | 2026-12-25 |
| **All lamps come on when a session is opened as head-fixed:** "At opening". Choosing head-fixed on wl-xcon's form is the confirmation: "No, the form's choice is enough", decided with the risk named, that one wrong click can light the eye lamp on a free head. Staff open only after the head is fixed. With a free head only the behavior cameras' lamps come on, once released. The confirmations in setup, in an empty booth and after 60 s of silence stay. Welfare item 2 ([§6.3](superpowers/specs/2026-12-24-eye-box-basler-changes.md)). *Replaces the second confirmation on screen at an opening (2026-12-24), and "On at opening, head asked", earlier the same day* | 2026-12-25 |
| They may be lit in an empty booth too: "Yes, same confirmation", with the eye lamp's limits. Welfare item 2 ([§6.3](superpowers/specs/2026-12-24-eye-box-basler-changes.md)) | 2026-12-25 |
| **If wl-xcon stops during a session, the lamps stay as they are:** "Stay on until closed". They stay lit until a person closes the session. Welfare item 2 ([§6.3](superpowers/specs/2026-12-24-eye-box-basler-changes.md)) | 2026-12-25 |
| **If the eye lamp's control voltage is not the one set:** "Warn only". The console shows it, and the lamp stays as it is. Welfare item 2 ([§6.3](superpowers/specs/2026-12-24-eye-box-basler-changes.md)) | 2026-12-25 |
| **The lamps also go dark when a program hangs:** "Yes, add them". They stay on only while the eye box keeps getting the sign that the session's and the control programs are alive, else dark in about 65 s; a lost close is sent again until it is answered. Welfare item 2 ([§6.3](superpowers/specs/2026-12-24-eye-box-basler-changes.md)) | 2026-12-25 |
| Motors: sideways and focus, if cheap; else focus only. Power is cut while recording. *The cheaper way was found* | 5, 9 |
| One tracker, two fixed keyed positions (direct view, stereoscope). Settings are saved per position; recalibrate after each swap | 10 |
| Background brightness varies a lot. Test the whole range; the console warns when a task's targets reach past what that brightness allows | 10 |

## Cameras
| Decision | Round |
|---|---|
| **The eye cameras are a Teledyne Blackfly S pair, BFS-U3-04S2M-CS, at 500 images a second** (2026-12-19). A 1000/s pair's cost and fans ruled it out. Not ordered. *Replaces "i dont want to commit yet" (15) and the fast pair with a Blackfly pair beside it (12)* | 2026-12-19 |
| Each camera leaves the booth on fiber, through one Newnex FireNEX-5000H+: "Newnex extender". Its booth unit runs on 12 to 24 V, the camera on 12 V at its GPIO plug | 2026-12-19 |
| **Tentative, nothing ordered: one Basler boA1936-400cm an eye, at 1000 images a second**, over coax to a capture card. Its copper through the booth wall is acceptable for this camera. *Would replace the Blackfly pair and its fiber units* | 2026-12-23 |
| The eye box as changed for the Basler cameras, five behavior cameras and head-free sessions: "Approve the design" ([the changes](superpowers/specs/2026-12-24-eye-box-basler-changes.md)) | 2026-12-24 |
| **If the count check before a session fails for one eye:** "Retry, then a person decides". The eye is started again by itself; if it fails again, a person may begin with a clear warning, and no vergence is sent ([§3](superpowers/specs/2026-12-24-eye-box-basler-changes.md)) | 2026-12-25 |
| **Scoring trials while it is unproved which pulse an eye's image belongs to:** "Yes, and mark it". Trials go on, the recording marks those samples as of uncertain time, and no vergence is sent meanwhile ([§3](superpowers/specs/2026-12-24-eye-box-basler-changes.md)) | 2026-12-25 |
| **If that doubt lasts:** "Finish the trial, then restart". The running trial is scored as normal and marked; the eye is started again before the next trial begins ([§3](superpowers/specs/2026-12-24-eye-box-basler-changes.md)) | 2026-12-25 |
| **If the eye cannot be started again in the middle of a session:** "Pause and call a person". The normal pause with a loud warning, without a time limit of its own; a person tries again, ends the session, or lets it go on with that eye's timing marked as uncertain. Welfare item 1 ([§3](superpowers/specs/2026-12-24-eye-box-basler-changes.md)) | 2026-12-25 |
| **After the eye box itself restarts during a session (welfare item 2):** "Back on by itself, with memory". The box keeps a permanent note of what was last confirmed and lights only if that still holds; any doubt is dark. Not taken: "a person confirms", "keep the current plan" ([§6.3](superpowers/specs/2026-12-24-eye-box-basler-changes.md), [the contract](contracts/eye-box.md#the-note-that-outlives-a-restart)) | 2026-12-25 |
| **The same after a real power cut to the box (welfare item 2):** "Only after a restart". Only a restart of the box's own software is bridged, within 60 seconds. After a loss of power, or for a cause the box cannot tell, the lamps stay dark until a person confirms again; the session stays open. The box itself enforces it. For the behavior lamps the PI changed this later that day: the next row ([the contract](contracts/eye-box.md#the-note-that-outlives-a-restart)) | 2026-12-25 |
| **The behavior lamps after a real power cut to the box (welfare item 2):** "Behavior lamps come back alone". "In an open session the behavior lamps come back by themselves after a power cut, and only the eye lamp waits for a person. The behavior video then has only a short dark gap, but lamps light up without anyone having looked." It changes the row above for these lamps only: the eye lamp stays dark until a person confirms. Not taken: that a person confirms for these lamps too. What it left open the next two rows answer ([the contract](contracts/eye-box.md#the-behavior-lamps-after-a-restart-or-a-silence)) | 2026-12-25 |
| **The behavior lamps after a longer power cut to the box (welfare item 2):** "Come back at any time". "As long as the session is open, the behavior lamps come back by themselves, even after an hour without power." Not taken, and named as the darker choice: that they stay dark after 60 seconds or more until a person confirms. The eye lamp's rules do not change, and neither did the rule for our own programs' silence, which he was asked about later that day (below) | 2026-12-25 |
| **The behavior lamps when the box itself seems faulty (welfare item 2):** "Come back in these cases too": the third restart within 10 minutes, a restart whose cause is unclear, and one that the PC forced. "The behavior lamps come back by themselves after every restart in an open session. Only the eye lamp waits for a person." Not taken, and named as the darker choice: that they wait for a person there | 2026-12-25 |
| **The lamps' behavior as built (welfare item 2):** "Yes, approve (Recommended)", with the description "The box's software is built to these rules. No animal before the real box is measured, including what it reports after a real power cut, and you have reviewed it again." Shown as ten short lines, made from the plan's list; what is left if two things fail together was the last of them. He saw the ninth as: "If our PC program or the cable falls silent, all lamps go off after about 65 seconds." It did not say who lights them again. So far there is a contract and a computer model, and no box ([the list](superpowers/plans/2026-12-25-eye-box.md#questions)) | 2026-12-25 |
| **The behavior lamps after our PC program was itself away for 60 seconds or more, as when the power fails in the whole room (welfare item 2):** "Behavior lamps come back too". "When the PC program is running again and the session is still open, the behavior lamps come on by themselves. Only the eye lamp waits for a person." Not taken, and recommended as the darker choice: that all lamps wait for a person. The box cannot tell this from a cable that was cut, so it is one rule ([the contract](contracts/eye-box.md#the-behavior-lamps-after-a-restart-or-a-silence)); see the next row | 2026-12-25 |
| **The behavior lamps after the cable alone was cut for a minute or more (welfare item 2):** "Yes, the same rule (Recommended)". "One rule for every interruption: the behavior lamps come back by themselves, and only the eye lamp waits for a person." | 2026-12-25 |
| **A session that nobody closed (welfare item 2).** He was asked whether it is all right that the behavior lamps could come on by themselves at night after a power cut, in an empty room or next to an animal, and stay on until someone closes the session: "Yes, no limit". "As long as the session is open, the behavior lamps always come back. Staff must make sure every session is closed." Not taken, and recommended as the darker choice: that a person confirms first once the session was opened more than 12 hours ago | 2026-12-25 |
| **A session open for very long:** "Message after 12 hours (Recommended)". "wl-xcon sends a message to the lab, for example by e-mail or Slack, saying which session is still open and since when. The lamps don't change because of it." As reported by wl-xcon, from its own dialog: the message goes to the person who opened the session first, and to the PI too if nobody confirms within 15 minutes | 2026-12-25 |
| What is built first once the eye box's basic software is done: "New file format first", version 2 of the session files with the packed video, before the rest of the eye box and the labeling page. All of it gets built | 2026-12-25 |
| **A box that restarts again and again (welfare item 2):** "After 3 in 10 minutes". Two restarts within 10 minutes are bridged by themselves; at the third the lamp stays off, a warning appears, and a person must confirm, which begins the count anew ([the contract, part 8](contracts/eye-box.md#8-what-the-tracker-keeps-to)) | 2026-12-25 |
| **The eye lamp's levels, as built (welfare item 2):** "Yes, approve". 0, 2, 3, 4, 6, 8, 10, 12, 15, 20, then steps of 5 to 70 W/m², nothing else and nothing rounded; no change while recording; 2 is offered first; after a restart the level it had, else 0 with the reason shown until a person sets a level. Seen with simulated lamps only: the meter reading, the head's confirmation and the switching off come to the PI on their own, before any animal. `CLAUDE.md` now says 70 as well ("Yes, change it") | 2026-12-25 |
| **No camera is chosen:** "cameras, i dont want to commit yet." *Replaces "Buy two now" (12) and "baumer is our standard at the moment" (13)* | 15 |
| A Blackfly pair beside the fast one, as the live backup and for the same-video comparison. wl-xeyes must read Blackfly video too. Not ordered | 12 |
| The PI buys. Agents never order | 12 |

## Recording
| Decision | Round |
|---|---|
| "we will compress data after the session and store on nas. have a switch for saving full vs condensed data". *Replaces a disk group on the tracker PC (14)* | 15 |
| Every full picture is kept until the tracker passes; then a few minutes a session plus every blink and every lost stretch | 3, 14 |
| How many hours a day one rig records eyes at most: "Up to 8 hours", "Several animals on one rig". Each day's video is packed overnight, so the eye computer and its drives are sized for it. (Before, asked about 4 hours: "Not sure yet", round 14) | 2026-12-25 |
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
