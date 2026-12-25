# What wl-xgaze asks of wl-sync, and what it agreed

Asked and answered 2026-12-12. wl-sync's answers come from its design and code; nothing has been
measured. **Tell wl-sync at once if the polarity, the
5 V level or the connectors change.**

| We asked | wl-sync's answer |
|---|---|
| Test 1000 exposures a second on the eye frame-time input (GPIO26) | Looks fine; on its backlog, not done. It records both edges, so 2000 events a second; a stall of about 0.5 s would overflow its buffer, which is detected and logged |
| May the eye box read the barcode output? | Yes: `CAM_SYNC_EYE`, back panel J13, a buffered 5 V output of its own with 47 ohm in series |
| Say that the eye box starts the eye cameras, at up to 1000/s | Agreed; on its backlog, not done |

The connectors above are the first board's. The lines go over fiber since: the next part.

## The two fibers between the sync box and the eye box (2026-12-25)

*Replaces "What this asks of the eye box" of 2026-12-12, which had a copper barcode input, an open-collector output and a pulse of 0.2 ms.* From [the eye box design, §8](../superpowers/specs/2026-12-19-eye-box-design.md#8-exposure-out-and-barcode-in-the-fiber-coding) and
[its changes, §3](../superpowers/specs/2026-12-24-eye-box-basler-changes.md#3-pulses-the-barcode-and-which-image-belongs-to-which-pulse). Nothing is built or ordered on our side.

**What the eye box sends you: agreed 2026-12-24.** One fiber, the left eye camera's exposure, up to 1000 a second.
1. **The start of the light is the start of an exposure. Its length says nothing.** Each is a light pulse of fixed length, 400 to 500 µs (450 planned), made in hardware with a short, constant
   delay that we measure and tell you. Please never read an exposure's length from this line: we log the exposure setting, and each change of it, ourselves.
2. **Dark is idle**, and is also what a pulled fiber or a box without power looks like.

**What we ask. Open, all of it.** We read the answers to 1 to 3 in your repository on 2026-12-25, on its branch `breakout-rev-b` at 555f46f (the layout rulings' number 160, and the schematic's generator). **Please
confirm them, or correct them:**

| | We ask | What we read there |
|---|---|---|
| 1 | **The barcode fiber's coding:** which level does light stand for, and what does your transmitter show while your board is off? Our box sets one jumper by it | **Light is the barcode high.** Dark is low, which is also the level between two codes, and your board without power |
| 2 | **The fiber's type** on your ST ports | 50/125 µm multimode, OM2 to OM4, not OM1; said there of the Juicer's line, whose parts are the same |
| 3 | **The spare receiver for a behavior camera's exposure:** is it still planned? We keep an empty transmitter position for it | A position is reserved (`U95`), its receiver not fitted until a behavior camera's exposure comes by fiber |
| 4 | **Test the exposure input at 1000 starts a second, through the fiber**, with pulses of 450 µs: every one counted, none merged. Asked on 2026-12-12 for the copper input | nothing found |
| 5 | **One barcode a second, always, while a session can run?** The box warns after 2 s without one | `wl_sync/barcode.py` on `main` (2024364) says one a second |

**To know:**
- **No exposures come while the left eye is held**: when it is started again between two trials, and during the check before a session and at a long pause. That is no fault.
- The speakers on your line-out path get perforated-metal enclosures from the start (the PI, 2026-12-19). It is wl-xcon's rig specification that carries it.
