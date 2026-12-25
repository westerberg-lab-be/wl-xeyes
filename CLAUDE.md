# Working conventions — wl-xgaze

These conventions bind every session (human- or AI-driven) working in this repository. They are
wl-xcon's (its `CLAUDE.md`), as they apply to an eye tracker, plus the clean-room rule.

## When you change what this package needs, or where it runs

Update `wl.yaml` in this repository, then run:

    pip install git+https://github.com/westerberg-lab-be/wl-manifest.git && wl-check

`wl-check` reads only this repository's manifest and fails only on this
repository's faults. It never reads another package, and once installed it
never touches the network — the install is the only step that does.

`wl-manifest` is public, so it needs no credential. It is not on PyPI, and that
name is unclaimed, so `pip install wl-manifest` installs something else.

The moments that require an edit:

| You changed | Update |
|---|---|
| a dependency on software the lab does not write | `third_party` |
| a dependency on another `wl-*` package | `requires` |
| where this software is deployed | `runs_on` |
| what a developer needs in order to work on it | `builds_on` |
| the package's stage, or what it is doing now | `lifecycle`, `status` |

`requires` is the only place an edge between two lab packages is written down
where the other package can see it. The dependency itself lives in
`pyproject.toml`, which nothing outside your repository reads.

A pinned version needs a `why`. The constraint is recoverable from the code;
the reason it exists is not, and it is the only part a future reader cannot
reconstruct.

`wlo stack <machine-class>` builds a real workstation from `runs_on`,
`builds_on` and `third_party` across every package, so a wrong line here puts
wrong software on a real machine. One of the eight original manifests declared
tools its own specs said the repository does not use.

## Before you write a claim about another repository

Open that repository's own documents and read the passage you are relying on.

Every falsehood found while building the registry came from not doing this: a
status copied from a checkpoint that had gone stale, three tool dependencies
read out of a paragraph describing the manual process a tool replaces, a
quotation that appears in no source. A green test suite caught none of them.

## What the lab already learned

Other sessions have paid for lessons and built tools you may be about to rebuild.
**Before starting work in a domain**, run `wlo learn <topic>` (`wlo learn` alone
lists the topics) and read what it points to. How to get `wlo` is in the
paragraph below.

**When you pay for a lesson**, write it in this repository's learnings file, in
the same commit, and declare the file under `learnings:` in `wl.yaml`.
**When you copy a tool from another repository**, declare it under `tools:` with
`forked_from`, at the full sha you copied. **When you carry a fix into a fork, or
decide not to**, move `forked_from.commit` to the commit you reconciled with.
**When you fix a tool here**, `wlo forks` compares against `origin/main`, so it
shows nothing until the fix is there. Once the fix is on `origin/main`, run
`wlo forks --of <this slug>`; every fork listed under the tool you fixed needs
the fix carried, or a decision recorded by moving its `forked_from.commit`.

For anything beyond this repository — what a package is called elsewhere, what
a machine class needs, which `wl-*` names resolve to nothing — use a
`wl-orchestrator` checkout (`pip install -e ".[dev]"`, editable matters):

    wlo show <slug>     what a package is, and what it is called elsewhere
    wlo stack dws       what a workstation needs, and why
    wlo host <name>     what one machine needs, from wl-stack's hosts.yaml
    wlo reconcile       wl-* names in the lab's docs that resolve to nothing
    wlo check .         this repository's manifest, from an orchestrator checkout
    wlo dependents <s>  who breaks if <s> changes what it publishes
    wlo learn [topic]   what the lab already learned about a topic
    wlo forks [--of s]  copies of a tool that are behind their original

Its `docs/known-gaps.md` records what is known broken; `docs/superpowers/specs/`
holds the design and the reasoning.

## Read order before touching code
1. `docs/CHECKPOINT.md` — where the build is, what is next, and what to read. Believe it.
2. `CLEANROOM.md` — what you may not open. Before anything else that searches the web.
3. `docs/backlog.md` — what is open, one line each.
4. The design, `docs/superpowers/specs/2026-12-12-wl-xeyes-design.md`, and the plan it names (the
   plan's header, then your task).
5. `docs/decisions.md` — what the PI decided. `docs/pitfalls.md` — the failures designed against.

## The clean room is absolute
- **Never open, fetch, search or quote the source, wiki, README, tutorials or repositories of
  OpenIris or OpenIrisDPI.** Papers about them are fine. If a search result shows any of it, stop
  reading, and write in `CLEANROOM.md` what was seen.
- **Three files in neighboring repositories hold facts taken from that source** (`CLEANROOM.md`
  names them). Whoever writes the finder, the validity rules or the simulated eyes does not open
  them. They serve wl-xcon's OpenIris adapter only.
- **Every choice of method gets a line in `CLEANROOM.md`** in the commit that makes it: the choice,
  the paper, who read it and when. A choice with no paper says "ours".
- Whoever installs or runs OpenIris does so in a separate session, outside this repository, and
  reports results only.

## No camera is chosen
- Nothing is ordered, and agents never order. The PI chooses (the design, §3.1).
- **No number that belongs to a camera appears in the code or its defaults.** Pixel size, image
  size, rate, µm per pixel, noise and line voltages come from `cameras/<model>.toml`. The design's
  800 × 620 example is an example. Distances in the finder and the validity rules are in mm at the
  eye, never in pixels.
- Every camera sits behind the one `camera` interface, and the finder knows nothing about it.

## Welfare: reviewed by the PI before any animal
Four items (the design, §7). Code that touches one names it in its commit and stays in a small file
of its own. A change to one after its review goes back to the PI.
1. The automatic pause and restart.
2. The lamp: the working level (70 W/m² at most for the eye lamp; all lamps together under about 90),
   the fixed cap, the meter reading before any animal, and who may open the cover. **No program can raise the lamp past the cap, and
   none turns it up by itself.**
3. The blink wait: reward comes 50 ms later, and a trial can end as "blink" with neither reward nor
   error.
4. The motors near the face: power cut while recording, and a person's confirmation at the rig.

## Rules
- **US English** everywhere (code, docs, comments).
- **This repository is public.** No home paths, personal names, e-mail addresses, vendor contacts,
  machine names or private details of the lab in any file. `tests/test_skeleton.py` catches paths
  and addresses; names are yours to catch.
- **No timing or precision claim without a measurement.** Every speed in the design is a TARGET. A
  number for this system comes from a script in `tools/`, with its record under
  `docs/measurements/`, and says which machine made it. A laptop's or CI's number is never a rig's.
  Literature numbers carry their source and date.
- **A refused position is never sent as a position.** An eye that is not good says why.
- **Sim first.** New functionality ships with a test on simulated eyes. Nothing merges red.
- **Hot-path discipline.** From image to sent sample: no allocation after start, no file or log
  writing, no lock another thread can hold, no unbounded loop.
- **The numpy finder is the judge.** The C++ finder is checked against it, and both against the
  simulated truth. A fix made in one is made in the other, in the same commit.
- **Prove a test can fail.** Break the code, see the test name the fault, put it back. Never run the
  suite, edit a test or `git add` while a mutation sweep is in flight.
- **A safety component ships with its consumer, or its absence fails.** Missing wiring refuses to
  start; it never does nothing quietly. Test the path, not the piece.
- **Dependency policy.** A new dependency needs a one-line reason where it is declared, a
  `third_party` entry in `wl.yaml`, and a line in `docs/dependencies.md` with its license read from
  the project's own files and the date (otherwise UNVERIFIED). A library under a copyleft or closed
  license also needs the PI's yes. Prefer boring, maintained libraries.
- **No fabrication.** A fact about outside software or hardware is read from the maker's own page
  and cited with a date, or marked UNVERIFIED.
- **Read the neighboring repository's source before specifying against it.** Not its README, not its
  manifest. Change nothing there: write what we need in `docs/asks/`.
- **Ask, do not file.** A decision that is science-facing, animal-facing or expensive to get wrong
  goes to the PI as a question when it arises. `docs/decisions.md` records the answer.
- **What is open lives in `docs/backlog.md`, one line per item** (`XY-NNN`). Closing one removes its
  line in the commit that does the work ("closes XY-007").
- **Leave the repository resumable.** A session ends by rewriting `docs/CHECKPOINT.md` in place, one
  page. A lesson that would cost the next session something goes in `docs/pitfalls.md`.
- **A "not yet" comment is a dated claim.** Name what it waits for, so the next reader can grep it.
- **The lab's colors, by hex, never by word.** Navy `#030711`, magenta `#C9187B` (one accent per
  surface), teal `#12A5A1` (`#0A6E6B` on paper), paper `#FAF8F3`, ink `#16202E`, quiet gray `#55606F`
  (captions), hairline `#8894A6` (rules only). Figure series in order: `#030711, #C9187B, #12A5A1,
  #452D81, #67B2EA, #6F809A`.
- **Polished visuals only** (the PI): no overlapping or clipped text in a pane, a figure or a
  mock-up. UTF-8 is declared first in any HTML.

## CI, kept small
A push runs one job. The full check (both compilers, the sanitizers, the neighbors' checkouts) is
started by hand, once per branch, just before its merge is asked for. No mutation job on pushes.
Its mutation job breaks only what the branch changed; run on `main` it breaks everything (the PI, 2026-12-24).

## When you change what this package needs, or where it runs
`wl.yaml` is this package's own declaration to wl-orchestrator. Update it, then run:

    pip install "wl-manifest @ git+https://github.com/westerberg-lab-be/wl-manifest.git@eadd902bf49ef52f049e8a3267316bd510d87120" && wl-check .

| You changed | Update |
|---|---|
| a dependency on software the lab does not write | `third_party` |
| a dependency on another `wl-*` package | `requires` |
| a format another package reads | `publishes` |
| where this software is deployed | `runs_on` |
| the package's stage, or what it is doing now | `lifecycle`, `status` |

## Branches and commits
The skeleton and the plan are on `main`. Later work builds on a branch, and `main` moves only on the
PI's merge, by name, after review and a clean full check. Imperative subject line; the body explains
why when it is not obvious. The history is part of the lab record.
