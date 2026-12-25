# Clean-room record

wl-xgaze does what OpenIris with its dual-Purkinje plugin OpenIrisDPI does, and is written **without
their code**. OpenIris is under the GPL; this repository is Apache-2.0. This file is the record that
the two never met.

## The rule
No one who writes wl-xgaze opens, fetches, searches or quotes the source, wiki, README, tutorials or
repositories of OpenIris or OpenIrisDPI. Published papers are allowed, theirs included. Whoever
installs or runs OpenIris works in separate sessions and reports results only.

If someone sees any of it by accident: stop, add a line under "Exposures", and that person does not
write the part it concerns.

## Facts from OpenIris that already exist in the lab
Listed on day one, as the design's §11 requires. **Allowed use: wl-xcon's OpenIris adapter, and the
test bridge that speaks the same message (the plan's Task 5). Never the finder, the validity rules or
the simulated eyes.** Their builders do not open these files.

| Where | What it holds | Where it came from |
|---|---|---|
| wl-xcon `wl_xcon/eye.py` | OpenIris's request, its JSON reply's field names, which reflection is P1 and which P4 | OpenIris's client and source |
| wl-xcon `docs/research/openiris-dpi.md` | The same, plus how OpenIris and its plugin are built | Their repositories and wikis, read 2026-08-30, before the clean-room rule |
| wl-xpreproc `wl_xpreproc/eye/ohdpi.py`, and its eye design | The recorded file's columns; a header function named in comments; a line quoted from the tutorial notebook; a quality formula | OpenIris source and the tutorial |

**And one whose source is data, not code.** wl-xcon's `docs/research/2026-09-27-p10-dpi-spike.md` was
written from papers. Its §7b measures the *numbers* in OpenIrisDPI's published tutorial recording (no
code, no notebook) and states three settings found in that recording. The simulated eyes take their
noise and jitter from §7b.8. The finder takes no setting from it: its starting values come from the
spike's own synthetic eyes (§7.3-7.4). Its own code, wl-xcon's
`docs/research/p10-dpi-spike/`, was written from the papers and may be read and reused here; the
finder's builder reads the spike's §3-§8 and leaves out §7b.1 and §7b.2.

## Who has read what
| Who | Date | Read | So |
|---|---|---|---|
| The session that wrote the design | 2026-12-12 | Papers; wl-xcon's `eye.py`; the spike | Wrote no code |
| The session that set up this repository and wrote the plan | 2026-12-12 | The design and studies; the spike; wl-xcon's `eye.py`; the first 40 lines of `openiris-dpi.md`; wl-xpreproc's `ohdpi.py`. No OpenIris page or repository | Writes no finder, validity or simulated-eye code. The plan's Task 3 is drawn from the design's §4.3-4.4 and the table below |
| The builder of the plan's Task 1, the live sample | 2026-12-12 | The design; Task 1 of wl-xcon's calibration-block plan, for the names of its reasons; it quotes a few field names of the message wl-xcon reads. None of the files above, and no OpenIris page or repository | Wrote the live sample's format and code, with nothing from that message |
| Task 2's builder (simulated eyes, the lamp's reach) | 2026-12-12 | The design; the spike's §5, §7b.8 and `synth.py`; Wu et al. 2023; Atchison and Charman 2024. None of the three files above; no OpenIris page or repository | May build what uses the simulated eyes |
| The builder of the plan's Task 4, the cameras | 2026-12-12 | The design; the plan; Task 1's code and report; Task 2's `cameras.py`, for what it refuses. None of the files above, and no OpenIris page or repository | Wrote the camera interface, its three back ends and the raw video format |
| The builder of the plan's Task 9, joining and the fast rule | 2026-12-12 | The design; Tasks 1 and 2's code; wl-xcon's `saccade.py` whole, and parts of `gaze.py` and `task.py`; Kimmel et al. 2012 and Drewes et al. 2014, as a reading tool reported them; the abstracts of Wildenmann and Schaeffel 2013 and Schweitzer and Rolfs 2020. None of the three files above, and no OpenIris page or repository | Wrote the rules, their contract and their trials |
| The builder of the plan's Task 3, the finder and the validity rules | 2026-12-12 | The design; Tasks 1 and 2's code; the spike's §3-§8 without §7b.1, §7b.2 and §7b.8 item 6; its `dpi_core.cpp` and `build.sh`. None of the three files above; no OpenIris page or repository; nothing on the web. **To note:** the spike's §7b.5 item 5 and §8 items 1 and 7, which were allowed, quote settings found in the published recording (pupil thresholds, a blur and an erosion radius). None was used, and nothing here thresholds, blurs or erodes | Wrote the finder, its C++ twin, the rules and their tests |
| The builder of the plan's Task 5, the program and the bridge | 2026-12-12 | The design; Tasks 1 to 4's code and reports; **wl-xcon's `eye.py`**, at its `main` and at its calibration block; its `simeye.py`, `simulate.py`, `calibration.py`, `gaze.py`, `run.py`, `task.py`, `visual_search.py` and some tests, in whole or part. Neither of the other two files above; no OpenIris page or repository; nothing on the web | Wrote the pairing, the sending, the program and the simulated session. Wrote the bridge from `eye.py` alone. Changed nothing in the finder, the validity rules or the simulated eyes, and builds none of Tasks 2, 3 and 12 |
| The builder of the plan's Task 6, the recorded files | 2026-12-12 | The design; the plan; Tasks 1 to 5's code and reports; wl-xpreproc's answers (`docs/asks/wl-xpreproc.md`) and, in its repository, how it marks a session done and where it keeps one. None of the three files above, and no OpenIris page or repository | Wrote the files' format, what writes and reads them, and their golden sessions |
| The builder of the plan's Task 7, the clocks | 2026-12-12 | The design; Tasks 1 to 5's code; RFC 5905; chrony.conf(5) 4.6 and clock_gettime(2) 6.19; search results and abstracts on keeping clocks together; wl-xcon's `gaze.py`, `run.py`, `welfare.py` and ADR-0009. None of the three files above; no OpenIris page or repository | Wrote the two clocks, the time messages, their contract and the tools that measure the cable. Changed nothing in the finder, the validity rules or the simulated eyes |
| The builder of the plan's Task 8, writing at full rate and the copy to the lab's storage | 2026-12-12 | The design; Tasks 1 to 7's code; the zstd 1.5.7 release (its licenses, its headers and how it is built) and the licenses of backports.zstd 1.8.1. None of the three files above; no OpenIris page or repository; on the web only those two projects' releases | Wrote the packed form of the video, the copying, the recorder's room on the drives and the tools that measure them. Changed nothing in the finder, the validity rules or the simulated eyes |
| The builder of the plan's Task 10, the commands, pictures, suggestions and mock-ups | 2026-12-12 | The design; the plan; Tasks 1 to 7's code and reports; wl-xcon's `web.py`, for how its pages look; the lab's style; libzmq's and cppzmq's own sources and headers. None of the three files above, and no OpenIris page or repository | Wrote the control, the pictures, the suggested settings and the mock-ups. Changed one line of the finder, in both languages: how exactly the pupil's edge is met beside its middle |
| The builder of the plan's Task 11, faults and the restarter | 2026-12-13 | The design; the plan; Tasks 1 to 8 and 10's code and reports; wl-xpreproc's answers (`docs/asks/wl-xpreproc.md`); parts of wl-xcon's `gaze.py`, `run.py` and `simulate.py`; adjtimex(2) and chrony.conf(5) 4.6. None of the three files above, and no OpenIris page or repository | Wrote the numbered recordings, the lab clock's state, `xgaze-run` and what each fault does. Changed nothing in the finder, the validity rules or the simulated eyes |
| The builder of the plan's Task 12, the re-read and the comparison with OpenIris | 2026-12-12 and 13 | The design; the plan; Tasks 1 to 10's code and reports, but not `wl_xgaze/bridge.py` and its test, left unopened; Ressmeyer et al. 2026, its methods of measuring noise, and the abstract of Engbert and Kliegl 2003, both on PubMed. None of the three files above; no OpenIris page, file format or repository; nothing else on the web | Wrote `xgaze-retrack`, the four tests and their page. Changed nothing in the finder, the validity rules or the simulated eyes |
| The merge of Tasks 11 and 12 | 2026-12-13 | The two tasks' reports and conflicting documents; parts of `src/record.cpp`, `src/record_files.cpp`, `src/copy.cpp` and `tests/test_copy.py`; the plan's Task 13. None of the three files above; no OpenIris page or repository; nothing on the web | Joined the two branches, renumbered Task 12's backlog items and pitfalls, and made one test wait for the file it reads. Chose no method |
| The builder of the plan's Task 12a, what the record leaves out | 2026-12-13 | The design; the plan; the completeness review of 2026-12-13; Tasks 1 to 12's code, reports and contracts, but not `wl_xgaze/bridge.py`, left unopened; wl-xcon only through `docs/asks/wl-xcon.md` and the live-sample contract; adjtimex(2) and Linux's `/sys` thermal and cpufreq files, from memory. None of the three files above; no OpenIris page or repository | Wrote what the hardware says of itself, the optical setup's id, the eye box's columns, and the new events |
| The builder of the plan's Task 12b, deeper pixels, audit images and DONE | 2026-12-13 | The design; the plan; the brief's account of the completeness review's G2, G6, G8 and G15 and of the PI's decisions on them; Tasks 1 to 12a's code, reports and contracts, but not `wl_xgaze/bridge.py`, left unopened; wl-xcon only through `docs/asks/wl-xcon.md` and its contracts; the BLAKE3 1.8.7 release archive (its READMEs, licenses, C sources and test vectors) and GitHub's list of its releases. None of the three files above; no OpenIris page or repository | Wrote raw video version 2, patches of more than 8 bits, condensed video's images that nothing the tracker sees chooses, and DONE with its BLAKE3 sums. In the finder changed only what it is given: the top 8 bits of a deeper image |
| The builder of the plan's Task 12c, DONE in wl-xpreproc's shape and the PI's video rule | 2026-12-13 | The brief; the controller's extract of wl-xpreproc's DoneMarker contract (`task-12c-donemarker-contract.md`), not that repository; the design; Task 12b's report, code and contracts. wl-xcon and wl-xpreproc repositories not opened; no OpenIris page or repository | Changed how `xgaze-copy` writes `DONE` (YAML, by hand) and moved its record to `recordings.json`; made condensed video the default of a session |
| The builder of XY-072, the lamp warning's dead band | 2026-12-16 | `CLAUDE.md`, this file, the checkpoint, the plan's Global Constraints; `faults.md`, `control.md`, `xeyes-files.md`; `src/control.cpp` and the code and tests it touches. None of the three files above; no OpenIris page or repository; nothing on the web | Wrote the band, its `warn` command and their tests. Changed nothing in the finder, the validity rules, the simulated eyes or the lamp's levels |
| The builder who followed wl-xcon's change of 2026-12-24, each eye judged by itself | 2026-12-24 | A filtered page of requirements for this change; `CLAUDE.md`; this file, in part; **wl-xcon's `eye.py`**, at its `main`; `wl_xgaze/bridge.py`, `tests/test_session.py`, `tests/conftest.py` and parts of `wl_xgaze/xconsim.py`. Neither of the other two files above; no OpenIris page or repository; nothing on the web | Changed what the session tests expect, and three descriptions. Changed nothing in the finder, the validity rules or the simulated eyes, and builds none of them later. Chose no method |

## Each choice of method, and its source
Every commit that makes or changes a choice of method adds or edits a line.

| Choice | Source | Read by, when |
|---|---|---|
| The signal is P1 − P4, and the order of the stages: shrink, pupil, P1, P4, refine | Ressmeyer et al. 2026, [doi](https://doi.org/10.1016/j.jneumeth.2026.110693) | The spike's session, 2026-09-27; the design's, 2026-12-12 |
| Fit a round bell shape plus a background to each reflection, rather than threshold it | Wu et al. 2023, [doi](https://doi.org/10.1167/jov.23.5.4), for fitting spots in digital dual-Purkinje tracking; general literature | The design's session, 2026-12-12 |
| A tilted background, a 7 × 7 pixel patch for P4, a fixed number of steps | Ours; sizes from the spike's synthetic eyes, re-set on the bench | 2026-12-12 |
| Pupil edge along rays, dropping rays that cross a lid or a reflection | Ours, from general practice | 2026-12-12 |
| Where the pupil is, roughly: the square darkest against the ring around it, at four sizes, on the shrunk picture. The whole picture every time, not first where the pupil last was | Ours; comparing a middle with its surround is general practice | The plan's Task 3, 2026-12-12 |
| The picture's noise: the middle variance of the small squares in the dark place, with the usual correction for a middle of variances (Wilson and Hilferty's) | Ours, from general statistics | The plan's Task 3, 2026-12-12 |
| One ray: the mean of three lines side by side; it ends where dark gives way to light that lasts, past anything as wide as P4; a ray far from its four neighbors is dropped | Ours | The plan's Task 3, 2026-12-12 |
| Lids over the pupil: the ellipse is fitted 25 times with more or less of the top and the bottom left out, and the one most rays agree with is kept, a near miss counting for less. Then again from its own center | Ours; the count is in the manner of robust fitting in general (Torr and Zisserman's MSAC, from memory, not read here) | The plan's Task 3, 2026-12-12 |
| A lid: the sharpest step in a strip's middle brightness, above and below the pupil, or where the pupil is cut short | Ours | The plan's Task 3, 2026-12-12 |
| P1's candidates are small round patches of full pixels away from the lids; one with a P4 in the right place comes first, then the one nearest to where P1 last was; two that nothing tells apart are refused | Ours, from the design's §4.3 | The plan's Task 3, 2026-12-12 |
| The fit: a bell averaged over each pixel, every pixel counting alike, place and width by Gauss and Newton's steps and height and background solved exactly at each. Weighting for P4's own photon noise would gain at most 1 to 9% and needs the camera's numbers | Ours; least squares in general | The plan's Task 3, 2026-12-12 |
| The best any fit can do, which P4 is judged against: the Cramér-Rao bound | Standard estimation theory | The plan's Task 3, 2026-12-12 |
| The ellipse through the edge points: direct least squares | Fitzgibbon, Pilu and Fisher 1999, in Halir and Flusser's 1998 form | The spike's session, 2026-09-27 |
| Predict P4's place from P1 and the pupil's center with a small per-animal model | Ours | 2026-12-12 |
| Every validity rule, the blink rule included | Ours; the 50 ms and 80 ms pads are wl-xpreproc's | 2026-12-12 |
| What the design left open there: how wide and how badly fitted P1 and P4 may be; a blink ends once the lids are seen open to 70% of their usual opening (the upper lid alone, where the lower is out of view), or after a second if they stay down; a speed too great is held against each signal by itself | Ours, set on simulated eyes | The plan's Task 3, 2026-12-12 |
| The live sample's layout, its marks and its rules (`docs/contracts/live-sample.md`) | Ours, from the design's §5. **Nothing here comes from OpenIris's message** | The plan's Task 1, 2026-12-12 |
| The raw video record and the push socket's answer (`docs/contracts/raw-video.md`), and what a camera says when there is no image | Ours, from the design's §4.1 and the plan's Task 4 | The plan's Task 4, 2026-12-12 |
| The simulated eye's noise and P4 jitter | The spike, §7b.8 | 2026-12-12 |
| The simulated eye: how far each part moves, its layout, brightness and spot widths | The spike's §5 and its `synth.py`, from Wu et al. 2023 and published figures | Task 2's builder, 2026-12-12 |
| The pupil drawn as a flat disc seen at a slant; lids as parabolas through two fixed corners; `p4_snr` read off the brightest pixel; where the extras sit | Ours | 2026-12-12 |
| The picture is not mirrored: looking to the subject's right moves everything to its left | Ours, from where the camera stands | 2026-12-12 |
| Drift speed, blink rate and how long a blink covers the pupil | The spike, §7b.8 | Task 2's builder, 2026-12-12 |
| Saccade duration and path, fixation length, lid speed | Ours, ASSUMED from general literature | 2026-12-12 |
| The eye the lamp's reach is traced through: four surfaces and a graded lens | Atchison and Charman 2024, [doi](https://doi.org/10.1111/opo.13406), Table 1, relaxed and normal-sighted; a misprint in its lens index is corrected, as `wl_xgaze/reach.py` says | Task 2's builder, 2026-12-12 |
| The middle of rotation 13.8 mm behind the cornea; the published P4 travel the trace is checked against | Wu et al. 2023 (its methods), the first after Fry and Hill 1962 | Task 2's builder, 2026-12-12 |
| How the trace finds its rays: Snell's law, fourth-order steps through the lens, Newton's method | Ours, general optics | 2026-12-12 |
| Joining fine and coarse: the mean difference of the last 0.5 s, held still on coarse; fine again after 50 ms of good | Ours, the design's §4.5 | The plan's Task 9, 2026-12-12 |
| What the design left open there: a whole image lost does not end fine, up to 50 ms; a P4 that did not last is left out of the mean; a first fine sample is given at once; times that do not go forward | Ours | The plan's Task 9, 2026-12-12 |
| The fast rule: 3 speeds running above 60°/s, or 2 samples past a line | Ours, the design's §4.5. Both kinds are standard, and their weakness (false alarms from a fixed speed, lateness from a line) is in Schweitzer and Rolfs 2020, [doi](https://doi.org/10.3758/s13428-019-01304-3) | The plan's Task 9 (its abstract), 2026-12-12 |
| A speed is the true visual angle between two samples; a movement fires once, until as many slow speeds run | Ours; the angle as in wl-xcon's `saccade.py` | The plan's Task 9, 2026-12-12 |
| How far a pupil's center moves as it changes size, for the trial of coarse gaze | Wildenmann and Schaeffel 2013, [doi](https://doi.org/10.1111/opo.12086); beside it Kimmel et al. 2012, [doi](https://doi.org/10.3389/fnbeh.2012.00049), and Drewes et al. 2014, [doi](https://doi.org/10.1371/journal.pone.0111197) | The plan's Task 9 (the first's abstract), 2026-12-12 |
| Pairing the eyes by pulse count, 0.5 ms for the later one, and what is said of one that is missing | Ours, from the design's §4.1 | The plan's Task 5, 2026-12-12 |
| The threads and what passes between them: the newest image in three copies, a queue from one thread to one other, a pipe to wake by | Ours, from the design's §4.2; all three are general practice | The plan's Task 5, 2026-12-12 |
| A pulse count that falls starts a new run; an eye whose count did not fall is believed again after 64 images | Ours | The plan's Task 5, 2026-12-12 |
| The bridge's JSON message and its request (`wl_xgaze/bridge.py`), a test tool | wl-xcon's `eye.py`, and nothing else | The plan's Task 5, 2026-12-12 |
| The recorded row, its columns and how a refused number is kept (`docs/contracts/xeyes-files.md`) | Ours, from the design's §4.4 and §5 and from what wl-xpreproc asked for. **Nothing here comes from OpenIris's files** | The plan's Task 6, 2026-12-12 |
| Condensed video: what is not near a loss is written in short files that are let go 2 minutes later | Ours, for the design's §5 | The plan's Task 6, 2026-12-12 |
| The files' checksum: CRC-32, read 8 bytes at a time | The checksum of zip and zlib; reading by table is general practice, written from memory | The plan's Task 6, 2026-12-12 |
| Events from any thread: a queue in which each place says whose turn it is | Vyukov's bounded queue, general practice, from memory | The plan's Task 6, 2026-12-12 |
| Time messages: four times, offset from the middle of the round trip | RFC 5905 (NTP), §8, [doi](https://doi.org/10.17487/RFC5905) | The plan's Task 7, 2026-12-12 |
| The quickest exchanges are the ones to believe, and half the round trip bounds the error | RFC 5905, §10; earlier in Cristian 1989, [doi](https://doi.org/10.1007/BF01784024), its abstract only | The plan's Task 7, 2026-12-12 |
| A straight line through the quickest tenth of the last 10 s | Ours, the design's §5. Fitting rate and offset to the quickest is general practice | The plan's Task 7, 2026-12-12 |
| The stated error: what one exchange of the last second proves by causality, moved to now by the fastest and slowest rate that all of them allow | Ours | The plan's Task 7, 2026-12-12 |
| Two exchanges that cannot both be true drop everything; 10 agreeing answers to trust again at first, 30 after a disagreement; not trusted after 2 s of silence (the plan's) | Ours | The plan's Task 7, 2026-12-12 |
| Rates at most 500 parts per million apart, changing by at most 20 in 10 s | Ours, ASSUMED. NTP's own limit for a clock's rate is 500, and it takes 15 for how far a clock wanders (RFC 5905, its example code and §7.2) | The plan's Task 7, 2026-12-12 |
| The camera's clock from the quickest arrivals, with the way here measured on the bench and stated as at least and at most | Ours | The plan's Task 7, 2026-12-12 |
| Of two cameras the surer is used, and neither if they disagree | Ours | The plan's Task 7, 2026-12-12 |
| Times never run backward: half speed until caught up, a new run past half a second | Ours; slowing a clock rather than setting it back is general practice (chrony, NTP) | The plan's Task 7, 2026-12-12 |
| A lid ends short of the pupil's edge only by more than the edge's own inexactness there, which grows toward the pupil's side | Ours | The plan's Task 10, 2026-12-12 |
| The commands, their answers and the small pictures (`docs/contracts/control.md`) | Ours, from the design's §3, §4.5, §5 and §6. ZeroMQ and msgpack as in wl-xcon. **Nothing here comes from OpenIris's messages** | The plan's Task 10, 2026-12-12 |
| A change of settings holds for both eyes from one pulse on, made ready beforehand and taken up by the eyes' own threads | Ours, for the design's §3.4 | The plan's Task 10, 2026-12-12 |
| Suggested settings: P4 looked for over a wide circle, its place learned from where it lay in most of the images, then limits set from how bright and how wide it was, each tried on the images and kept only if more are measured | Ours; `learn_p4_model` as in Task 3 | The plan's Task 10, 2026-12-12 |
| Old settings are offered again when twice as many samples are lost | Ours, the design's §3.4 | The plan's Task 10, 2026-12-12 |
| A re-read of patches: the kept pixels are laid in a picture drawn around them (the pupil where it was found live, or a disc where the model then expects P4), the very finder looks at it, and a spot counts only if all the pixels it was fitted to were kept | Ours | The plan's Task 12, 2026-12-12 |
| What a re-read cannot know is marked 8, "not read again"; a P4 from patches is judged with the pupil and lids found live | Ours, the design's §4.4: a number is good only if something shows it | The plan's Task 12, 2026-12-12 |
| Noise between two trackers: the white-noise RMS from the mean power above 200 Hz, at 500 images a second, between movements | Ressmeyer et al. 2026, [doi](https://doi.org/10.1016/j.jneumeth.2026.110693), its methods | The plan's Task 12, 2026-12-12 (PubMed) |
| The spectrum: pieces of 0.128 s, half over each other, a line taken out, a Hann window, averaged; the band 200-250 Hz at any rate | Welch's method, general practice; the sizes are ours | The plan's Task 12, 2026-12-12 |
| Movements left out of the noise: faster than 6 times the usual speed (a spread taken from medians), on the mean of both traces, for 6 ms and 10 ms around | Engbert and Kliegl 2003, [doi](https://doi.org/10.1016/s0042-6989(03)00084-1), the rule from memory; taking the mean of both, and the times, are ours | The plan's Task 12, 2026-12-12 (its abstract) |
| Both traces on one scale before their noise is compared; degrees from one flat map fitted to OpenIris's numbers at the dots | Ours; least squares in general | The plan's Task 12, 2026-12-12 |
| Place: the middle of the middles of the looks at each dot; scale as the middle slope between dots; the offset is what is left | Theil and Sen's slope, from memory; the rest ours, from the design's §8 | The plan's Task 12, 2026-12-12 |
| Every 95% range: the looks at the dots drawn again 1000 times | Efron's bootstrap, from memory | The plan's Task 12, 2026-12-12 |
| "Not enough" as a third answer, and every number that leads to it | Ours | The plan's Task 12, 2026-12-12 |
| What the people label (open, moving, closed, unclear), what a blink is in it, and that a pass must hold for both agreed and by each alone | Ours, from the design's §8 | The plan's Task 12, 2026-12-12 |
| Our table for a program's results (`wl_xgaze/compare.py`, `docs/contracts/comparing.md`) | Ours. **Nothing here comes from OpenIris's files**; its operator brings its results to it | The plan's Task 12, 2026-12-12 |
| That two tables number the same images: how alike both traces' speeds are, minute by minute, at every shift up to half a second | Ours; cross-correlation in general | The plan's Task 12, 2026-12-12 |
| Packed video: the mean picture of 32 images taken off each, then zstd's quickest level (`docs/contracts/xeyes-files.md`) | Ours, from trials on simulated images (`docs/measurements/dev-mac/2026-12-12-compress.md`); taking an average off a run of images is general practice | The plan's Task 8, 2026-12-12 |
| The order of the copying, the mark on the lab's storage, and a lock as the sign of an open session | Ours, from the design's §3.5 and general practice | The plan's Task 8, 2026-12-12 |
| What is given up as a drive fills, and when | The design's §7; ours, how much room is kept for patches (4 h) and for measurements (8 h) | The plan's Task 8, 2026-12-12 |
| What the console is told of the drive, and that files waiting to be copied are counted where they lie | Ours, from the design's §3.4, §3.5 and §7 | The plan's Task 8, 2026-12-12 |
| How this PC's calendar clock stands, as the kernel says it, told at the start, at each change and once a minute | adjtimex(2), [its page](https://man7.org/linux/man-pages/man2/adjtimex.2.html); when it is told is ours, as wl-xpreproc asked | The plan's Task 11, 2026-12-13 |
| A folder for each recording, and the numbers they take | Ours, agreed with wl-xpreproc | The plan's Task 11, 2026-12-13 |
| The middles of a count's first half second, worked back from the camera's own times (`files.open(…).middles`) | Ours | The plan's Task 11, 2026-12-13 |
| When a tracker that stopped is started again, and when it stays down (`src/restarter.hpp`) | Ours, with the design's §7 numbers. Watching a program from another one, and giving up after so many starts in so long, is general practice (Erlang's supervisors, systemd) | The plan's Task 11, 2026-12-13 |
| What is kept for the next start: two slots in shared memory, written in turn | Ours; writing in turn so that one is always whole is general practice | The plan's Task 11, 2026-12-13 |
| A dim lamp seen by P1's brightness against what it was at the start | Ours, from the design's §7. The 0.7 is ASSUMED | The plan's Task 11, 2026-12-13 |
| Once said, the dim lamp is said until P1 is back above 0.7 by a band, 0.05 if not set otherwise on the console, also through a restart and while no image comes (XY-072) | Ours, a dead band as in general practice; the PI's yes of 2026-12-16. The 0.05 is ASSUMED | XY-072, 2026-12-16 |
| What the hardware says of itself goes into the files, read back from it and never copied from the settings; null where it says nothing | Ours, for the completeness review of 2026-12-13 | The plan's Task 12a, 2026-12-13 |
| The optical setup's id: the CRC-32 of the optics and the lamp as JSON with sorted keys, never 0 | Ours; CRC-32 as for the files | The plan's Task 12a, 2026-12-13 |
| The simulated camera's warmth: 30 °C at power-on toward 40 °C, a tenth of the way each minute | Ours, ASSUMED; a model, not a camera | The plan's Task 12a, 2026-12-13 |
| The simulated eye box: it made every pulse that has a row, and both exposures began together | Ours, from the design's §3.3 | The plan's Task 12a, 2026-12-13 |
| The PC's warmth: the warmest thermal zone the system calls the processor's, and its cores' speeds, from Linux's `/sys` | Linux's sysfs thermal and cpufreq files, from memory, UNVERIFIED against their documentation | The plan's Task 12a, 2026-12-13 |
| A row's `lab_error_ns`: the kernel's largest error of the calendar clock, plus the middle's on this PC's clock | adjtimex(2) (`maxerror`), as for `lab_clock`; the sum is ours | The plan's Task 12a, 2026-12-13 |
| A simulated image comes the moment its exposure ends, and no camera's may come sooner | Ours; it cannot come before its light is in | The plan's Task 12a, 2026-12-13 |
| Raw video version 2: each image's depth and pixel layout (mono8, 10 and 12 bits packed, 16 bits), its lines, trigger count and gain, in a header of 72 bytes | Ours; the names of the layouts are GenICam's pixel format names, from memory, and that a camera packs them as we do is UNVERIFIED (XY-002) | The plan's Task 12b, 2026-12-13 |
| The finder sees the top 8 bits of a deeper pixel; patches keep every bit, as u16 where either camera sends more than 8 | Ours, the PI's decision of 2026-12-13 | The plan's Task 12b, 2026-12-13 |
| Condensed video's images that nothing the tracker sees chooses: one each 100 ms by the pulse count, 2 s at the start of each minute of the lab's clock | The PI's decision of 2026-12-13; how they are picked is ours | The plan's Task 12b, 2026-12-13 |
| `DONE`: what it lists, when the copy writes it, and once only by a second link that fails if the name is had | Ours, agreed with wl-xpreproc and the PI; link(2) failing with EEXIST is POSIX | The plan's Task 12b, 2026-12-13; in wl-xpreproc's shape since Task 12c |
| `DONE`'s YAML shape: keys, order, `files` of `{path, bytes, blake3}` | wl-xpreproc's DoneMarker v1, as the controller's extract states it (2026-12-13) | The plan's Task 12c, 2026-12-13 |
| BLAKE3 for `DONE`'s sums: its reference C code, and a reading of it in Python | The BLAKE3 specification and its reference implementation (BLAKE3-team/BLAKE3, 1.8.7, CC0); the Python is written from memory of the BLAKE3 specification, not read for this, and checked against the release's test vectors | The plan's Task 12b, 2026-12-13 |
| An image of the video is matched to its row for `images.csv` by its pulse and its camera's time, and by its arrival where the camera gave no time | Ours, as in `wl_xgaze/files.py` | XY-141, 2026-12-25 |

## Exposures
None.
