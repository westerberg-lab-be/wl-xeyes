# What wl-xgaze asks of wl-xspectator

Nothing here is done in wl-xspectator by us. **All of it is open** unless a line says otherwise; written 2026-12-25.

**What this is about.** The eye box is one shielded box in the booth. It starts the eye cameras, and starts, feeds and lights your five behavior cameras. Your lamps are in our welfare item 2, together
with the eye lamp. What we ask rests on [the box's design](../superpowers/specs/2026-12-24-eye-box-basler-changes.md) (approved by the PI on 2026-12-24, with the PI's answers of 2026-12-25) and
[its plan](../superpowers/plans/2026-12-25-eye-box.md). Nothing is built or ordered. What was read in your repository first, on 2026-12-25 at abb336f: your designs of 2026-12-24 for head tracking and for the Basler
cameras.

## 1. What the box gives you

- **For each of five cameras:** a trigger on its isolated Line 1, the barcode on Line 2 (5 V), and its supply with a fuse of its own. Face and front cameras 100 times a second; the body cameras 100 or 50, set before a session.
- **For each lamp two lines, flash and mode, and a supply that the box can switch off.** Dark: both low. Flash: a pulse on the flash line with each face trigger, starting 70 µs after it and 1.05 ms long, as you
  asked. Steady: the mode line active. A cut wire, a short to ground or a box without power is low on both.
- **Which eye pulse started each picture** is in the box's record of every pulse, for the finer time that you asked for.

## 2. The lamps: welfare item 2

1. **The connector and the levels of the two lines.** The box's lamp circuit waits for them (the plan's Task 23): voltage, current, what counts as high, the connector, and the lamp's supply voltage and highest current.
2. **Safe with both lines active:** an active mode line selects the low steady current, whatever the flash line does. This is your rule, that no single fault gives steady light at the flash current, seen from our side.
3. **What does the lamp do when its flash line is on for 17.5% of the time?** Your electronics hold the flash to 15%. A circuit in the box ends every flash after 1.15 to 1.40 ms and takes no new one until 8.0 ms or more after the
   last began. So if the box's program fails, the line can be on for 1.40 ms in every 8.0 ms, which is 17.5% (COMPUTED), over your limit. Does the lamp then hold to 15%, go dark, or stay on? **Please make the answer a condition when the
   lamp is chosen.** At 17.5% without your limit the lamps would add 7.0 W/m² at the fixed head's distance instead of 6 (COMPUTED from your 40 W/m² at the flash current).
4. **The light at the nearest place the eyes can reach.** The PI decided on 2026-12-25 that the behavior lamps come on in any open session, with a free head too, **and that they stay dark in every session until the PI has
   seen this number.** As soon as the lamp is chosen we need, for each lamp and for all together:
   - W/m² at that place in flash, in flash stuck on, at 17.5%, and in steady at your limit;
   - the place itself, measured in the booth with every chair in use, not taken from a drawing.

   It is computed first and then measured with a light meter, without the eye lamp and with it at 70 W/m² (the plan's Task 33). **A change of the lamp, its place, its supply, its optics or the flash's length closes the gate again, so tell us of one.**

## 3. Two things in your design of 2026-12-24 that the PI has since decided otherwise

1. **Its §3, "a second confirmation on screen", is replaced for the opening of a session** (the PI, 2026-12-25: "No, the form's choice is enough"). Choosing head-fixed on wl-xcon's form is the confirmation, and all lamps come on at that
   moment. The form has no default and remembers nothing. Second confirmations stay for setup, for an empty booth, and after 60 s of silence. With a free head the eye lamp stays dark, as you have it.
2. **Its §3, "a mode that does not meet it there is not used head-free":** we keep no list of modes for a free head. The release of point 2.4 holds for every session, since the box cannot know which animal can
   reach where. Which modes are released is the PI's to say, by those numbers.

## 4. Cables and mounts: one ground

The box feeds your cameras, so their ground is its ground, and the barcode's input is not isolated in the camera. To keep that the only connection:
1. **Network cables that do not join the camera's shell to the switch's.** You were checking cables without a shield: what did you find?
2. **Mounts that insulate each camera's housing.**

Both are part of the noise test at the rig.
