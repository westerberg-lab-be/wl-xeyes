# What wl-xeyes asks of wl-stack

Nothing here is done in wl-stack by us, and none of it has been sent yet. Checked in its files on 2026-12-12: they name no
time service for either PC of a rig.

**What is not asked:** samples do not travel on lab time. The tracker asks the rig's own clock, over their cable
([the contract](../contracts/time-messages.md)), and needs no time service for that. Lab time is for the files: it is how a person, and
wl-xpreproc where the barcode fails, knows which recording belongs to which hour.

## On the tracker's PC, and on the rig's PC

1. **Lab time, from `time.wl.works`,** the same source for both, by chrony.
2. **Set once, when the PC starts.** `makestep 1.0 3` sets a clock that is far off only in the first three updates. After that it
   is only ever led.
3. **Led slowly.** `maxslewrate 10`, in parts per million. **This is the part that matters to us.** Linux's monotonic clock cannot be
   set, but a time service speeds it up and slows it down, and chrony by default may do so by 83,333 parts per million. What we
   promise of a sample's time rests on two monotonic clocks whose difference in rate changes by less than 20 in 10 s. Past that the
   samples say "not trusted", or for up to a second are wrong.
4. **No sleep.** Neither PC suspends: the monotonic clock does not count a suspended PC's time.
5. **The cable between the two is theirs alone,** with fixed addresses, and no time service runs over it.

Sources, read 2026-12-12: chrony.conf(5), version 4.6, for `makestep` and `maxslewrate`; clock_gettime(2), Linux man-pages 6.19, for what
moves `CLOCK_MONOTONIC`. Whether `maxslewrate` alone keeps the rate that steady has not been tried: `tools/measure_clock.py` on the
two PCs shows it (XY-023).
