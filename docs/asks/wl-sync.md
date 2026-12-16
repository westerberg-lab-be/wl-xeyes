# What wl-xeyes asks of wl-sync, and what it agreed

Asked and answered 2026-12-12. wl-sync's answers come from its design and code; nothing has been
measured. Rev B of its board needs no change for us. **Tell wl-sync at once if the polarity, the
5 V level or the connectors change.**

| We asked | wl-sync's answer |
|---|---|
| Test 1000 exposures a second on the eye frame-time input (GPIO26) | Looks fine; on its backlog, not done. It records both edges, so 2000 events a second; a stall of about 0.5 s would overflow its buffer, which is detected and logged |
| May the eye box read the barcode output? | Yes: `CAM_SYNC_EYE`, back panel J13, a buffered 5 V output of its own with 47 ohm in series |
| Say that the eye box starts the eye cameras, at up to 1000/s | Agreed; on its backlog, not done |

## What this asks of the eye box (the design, §3.3)

1. **Barcode input:** high-impedance 5 V logic, **no 50 ohm termination**. Isolated if the box or a
   camera is grounded anywhere else, as the connector's shell is wl-sync's signal ground.
2. **Exposure output** (`CAM_FRAME_EYE`, back panel J17B): open collector, sinking about 5 mA (wl-sync
   pulls the line to 5 V through 1 kilohm), **low at the start of the exposure**. Only the falling edge
   is timing; the exposure's length is never read from that record.
3. **The line must be back above about 2.6 V before the next exposure.** At 1000/s with 0.95 ms
   exposures only 0.05 ms is left for that, which a slow isolator cannot do. **So the box sends a short
   pulse of fixed length (0.2 ms) at each exposure's start**, not a copy of the exposure (our call).
   Check on the bench: every pulse counted, none merged, at 1000/s.
