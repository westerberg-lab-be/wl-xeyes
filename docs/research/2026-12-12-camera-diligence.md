# Camera check before buying: two Baumer VLXT-06M.I for wl-xeyes

Written 2026-12-12. **Every web page below was read on 2026-12-12** unless a line says otherwise.
"(search text)" means a search engine's extract, not the page. ARITHMETIC, INFERENCE, ESTIMATE and UNVERIFIED mean what they say.
Other documents named here: "camera study" = [2026-12-12-cameras.md](2026-12-12-cameras.md); "S0" and "P10 spike" = wl-xcon's hosts-and-hardware design and its `docs/research/2026-09-27-p10-dpi-spike.md`.
Nothing here was measured on our rig. No one was contacted. OpenIris was studied only through its two papers.

## Verdict

**Buy with conditions.** I tried to rule this camera out and could not. Nothing published shows it failing a requirement.
Four things could still do so, and all four can be settled by e-mail or in the first days:

1. **The quiet sensor mode.** The published noise (22 electrons) is the noisy mode. Baumer says this camera line has a "High" mode for dim light and short exposures, and its software has the switch. The noise in that mode, and whether it still reaches 1000 images/s, are UNVERIFIED. By my arithmetic the camera passes even without it, with the gain turned up.
2. **When the barcode line is read.** The line state can travel with each image, but the manual does not say at what instant in the exposure it is read.
3. **Return terms.** The dealer takes back only "unused" items within 14 days and may keep 10%. Testing a camera is using it. Get written permission to test.
4. **Sensor supply.** One large distributor marks this Sony sensor "end of life". No Sony or Baumer notice was found. Ask.

**One thing must be built whatever the answers are:** the camera's inputs need 11-30 V. Our sync box sends 5 V, which the camera reads as "off" or as nothing definite.
A small 5 V to 24 V driver is needed for the trigger and the barcode.

**Do not rush for the 15 December price rise** shown at the dealer. The purchase is planned for January or later, and the answers matter more than the increase.

### Requirement by requirement

| Requirement | State | Why |
|---|---|---|
| 1000 images/s, whole eye, each camera | **Published, not tested** | 1578-1609/s at full image, also when triggered (§3.2) |
| Both cameras start together from one pulse | **Published, not tested** | Fixed trigger delay of about 29 µs; jitter not published (§3.3) |
| Frame counter and camera time on every image | **Confirmed in manual and SDK** | FrameID, Timestamp (§3.1) |
| State of an input line with every image | **Field exists; instant unknown** | LineStatusAll (§3.1) |
| Exposure output for the sync box | **Yes, with the right setting or a converter** | 24 V-type output; must never push 24 V into the 5 V box (§3.4) |
| Low, steady delay to memory | **Unconfirmed** | No figure published for this camera; about 0.7-1.2 ms after exposure by arithmetic (§5) |
| Hours without lost images | **Unconfirmed** | Network margin is large; nobody has published it for this model (§5) |
| Linux | **Yes** | Maker's software and an open one (§1) |
| 850 nm | **Yes, value for this model unpublished** | About 19% on the sister sensor (§4) |
| Noise at or below 0.4 arcmin | **Passes by arithmetic** | 0.08-0.29′ per sample (§4) |
| Moving image window | **Probably live; speed unknown** | Little need for it at 0.3× (§3.5) |
| Raw video, about 1 GB/s | **Yes, PC choice** | 0.99 GB/s for two (§5) |
| Open code for other labs | **Yes** | License allows it; open alternative exists (§1) |

## 1. Software: what leaving the Blackfly means

### 1.1 The maker's software (neoAPI)

- **What it is.** One library for Baumer GigE and USB cameras, in C++, C# and Python. Version **1.6.0** is the newest found; its files are dated 14 January 2026, and it added Python 3.13 and "standardized camera update".
  Read from the package itself, in a [public copy](https://github.com/chewcw/baumer-calibr); version 1.5.0 is in [another public copy](https://github.com/Staaaaaaaaar/baumer_neoapi_ros2).
- **Upkeep.** The changelog runs from 1.1 to 1.6 without dates. Baumer's own pages refuse automated reading, so the official release dates are UNVERIFIED.
- **Systems.** 64-bit Windows and Linux, plus ARM. "If you are using Linux no driver needs to be installed" (package README). So **there is no kernel module to break at each Linux update.**
  The README names no supported Linux versions. The GigE library asks for nothing newer than glibc 2.17 (read from the file), so any current distribution should run it (INFERENCE). Others use it on [Ubuntu 22.04](https://github.com/Staaaaaaaaar/baumer_neoapi_ros2) and [Ubuntu 24.04](https://github.com/nicomontouto/baumer-vlxt-capture).
- **Do not `pip install neoapi`.** The package of that name is another company's; Baumer's README warns about it.
- **What the headers offer that we need:** our own memory buffers, a callback per image, a callback per camera event with the camera's timestamp, per-image extra data by name, and `IsLastImage`-style checks for several regions.

### 1.2 License: may open code depend on it? Yes

- The license inside the neoAPI 1.5.0 and 1.6.0 packages is titled for the "Baumer GAPI SDK". Its central sentence: "Permission is hereby granted, free of charge, to any person obtaining a copy of this Software to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies" (same two public copies).
- **Conditions:** keep the notice; you bear third-party claims that come from your use; results of reverse engineering may not be passed on. Parts inside are LGPL v3, and the GenICam runtime has its own notice.
- **So:** our Apache-2.0 code may call it, and we may even pass it on. Recommended anyway: **do not put it in our repository.** Let each lab download it, and build without it when it is absent. This is my reading, not legal advice.
- ADR-0004 asks for permissive dependencies. This license is close to one but is a company's own text with an indemnity clause. It needs an entry there, in the capture-library decision already owed.

### 1.3 The open alternative (Aravis), and the best news in this section

- [Aravis](https://github.com/AravisProject/aravis) is an open library for any GigE Vision or USB3 Vision camera: LGPL-2.1-or-later, releases 0.8.37 and 0.9.3 on 26 November 2026, code still changing in December.
- **Its author added this exact camera, `Baumer:VLXT-06M.I`, 800×620, to its test set on [22 November 2026](https://github.com/AravisProject/aravis/commit/a4e9559a).** A user also found the 12-megapixel VLXT-123M.I "works perfectly" in [August 2020](https://github.com/AravisProject/aravis/issues/227).
  The entry turns off only the multi-part check, so the checks for trigger, timestamps and per-image data are meant to run on it (INFERENCE; the results are not published).
- It asks again for lost packets, reads per-image data, and has a fast Linux receive path. Camera **events** were added to its main branch only in [late November](https://github.com/AravisProject/aravis/commits/main), so treat them as new.
- **Not shown anywhere:** Aravis holding 1000 images/s from this camera. A different 10 GigE camera ran at 1.1 GB/s without loss, [but on a Mac and with patches](https://github.com/AravisProject/aravis/issues/1132). UNVERIFIED for us.
- LGPL is copyleft, so using it reopens ADR-0004. Linked as a separate library it does not change our own license (INFERENCE).

### 1.4 Standards, and living beside Spinnaker

- The camera follows GigE Vision 2.0 ([dealer](https://www.1stvision.com/cameras/models/Baumer/VLXT%2006M.1)) and GenICam: Baumer's manual says "strict compliance with the GenICam standard allows third-party software" ([manual V2.6, p. 53](https://www.manualslib.com/manual/2890933/Baumer-Vlxt.html)).
- Baumer and Teledyne libraries can be installed on one PC in principle. Both bring GenICam files, so load each in its own process. Not tested by anyone I found (UNVERIFIED).

### 1.5 What changes for development

| | Staying with Blackfly | Baumer |
|---|---|---|
| Tracker code to reuse | OpenIris and its plugin, which are Windows, C# and GPL, and which our clean-room rule bars us from using anyway | none |
| Public examples | large ecosystem (not counted) | about seven small public projects found |
| What we write for the camera | one Spinnaker back end | one neoAPI back end, about the same size |
| Driver on Linux | Spinnaker, plus raising the USB memory limit | none; set the network card and buffers |
| License | Teledyne's own; redistribution terms UNVERIFIED | free to pass on |

- **The closest public example** is a Linux recorder for the sister VLXT-17M.I: Ubuntu 24.04, neoAPI 1.6.0, Intel X550 card, raw recording at 660/s, about 1.16 GB/s, with frame number and camera time. Its README says it was **tested only with its simulator**, and it has no license file, so read it for ideas and copy nothing ([repository](https://github.com/nicomontouto/baumer-vlxt-capture)).
- **What we lose is examples and company, not working code.** Finding, fitting and calibration are ours in both cases.
- **Recommended shape:** one small camera interface (open, set, start, next image with its facts, stop), with three things behind it: the **simulated camera and file player first**, **neoAPI second**, **Aravis third**.
  The Aravis one is the open path for other labs, and it can check whether a fault lies in Baumer's library.
- **Is a Spinnaker back end cheap to keep?** Do not write one. Aravis also drives USB3 Vision cameras such as the Blackfly, so the third back end should cover it (INFERENCE; not tested here). Write Spinnaker only if a lab needs it.
- **Work estimate (ESTIMATE):** the neoAPI back end, a few hundred lines and one to two weeks, most of it testing for lost images. The 24 V driver adds an evening of soldering or a small board.

## 2. The OpenIris backup

### 2.1 Can it run on these cameras? Not as published

- OpenIris is C#, Windows-only, with a plugin for each camera type. Its example plugin is for **two Blackfly S BFS-U3-04S2M** ([Sadeghi 2024](https://doi.org/10.1145/3649902.3653348), read on PMC10925248). That is the $361 camera.
- The dual-Purkinje plugin paper used two **BFS-U3-16S2M-CS** at 500/s ([Ressmeyer 2026](https://doi.org/10.1016/j.jneumeth.2026.110693), read on PMC12900282). Neither paper mentions Baumer.
- Live use with Baumer would need a new C# plugin under its GPL license, by someone who does not write our tracker. Possible, and not worth it.

### 2.2 The choices

| Choice | Cost | Gives a live backup? | Gives the same-images comparison? |
|---|---|---|---|
| **A. Keep or add a Blackfly pair** | 2 × [$361](https://www.teledynevisionsolutions.com/products/blackfly-s-usb3/?model=BFS-U3-04S2M-CS&vertical=machine%20vision&segment=iis) = **$722** (04S2), or $1,113 (16S2, as in the paper), plus the planned $148 USB card; also the Windows drive | **Yes**, on published hardware, at up to 500/s | **Yes, cleanly:** record from it, run both programs on the recording |
| **B. Convert our Baumer video and run OpenIris offline** | $0 and about a day for someone outside our tracker work | No | **Probably** |
| **C. Drop it** | $0 | No | Only on recordings already in hand, or against published figures |

- **Why B should work:** the first paper describes a function that opens video files, and offline and batch reprocessing of recordings. **Why it might not:** neither paper names the file format, whether 8-bit 800×620 video is accepted, or how its settings suit a smaller P4 (about 1.1 pixels wide here). All UNVERIFIED.
- **B also has a fairness question.** The dual-Purkinje method in the paper was tuned for another camera and scale. If it does badly on our video, we cannot tell a bad match from a bad method.

### 2.3 Recommendation, and the PI's pass test

The pass test needs **the same images through both programs**. It does not need both programs to run live on the new cameras.

> **CORRECTION, 2026-12-12: the next item is wrong.** The published tutorial recording has NO video, only per-frame positions (P10 spike, sections 2, 3 and 7b). No set of images in hand lets both programs run on the same frames. The comparison therefore needs a Blackfly pair, or OpenIris reading our own video (unverified).

1. **Now, free:** run the comparison on the published recording that the P10 study already used. It was made with that system, so it is the fairest set of images there is.
2. **Before ordering, free:** someone outside the tracker work makes a 10-second simulated 800×620 clip and checks that OpenIris opens it and finds P4. That settles B.
3. **Buy the $722 Blackfly pair only if** step 2 fails, or if an experiment is booked before our tracker passes. Those cameras were listed as in production, at four weeks or less (camera study, 2026-12), so the choice can wait.

**In plain terms: choosing Baumer ends OpenIris as a plug-in spare on the same cameras.** It stays a full spare for $722 plus the USB card, and it stays the yardstick for free.

## 3. Features, one by one

Main sources: [manual V1.1, 2019](https://www.1stvision.com/cameras/Baumer/dataman/Baumer-VLX-User-Guide.pdf) (family; before this model); [manual V2.6, 2022](https://www.manualslib.com/manual/2890933/Baumer-Vlxt.html) (covers this model);
[technical data sheet of the sister VLXT-71M.I, 2021](https://www.argocorp.com/software/DL/Baumer/common/DL_file/document/VLX/TDS/TDS_VLXT-71M.I_EN_20211103.pdf) ("the sister sheet"); this model's own technical sheet, only as [search text](https://manualzz.com/doc/55316785/). Baumer's own site refuses automated reading.

### 3.1 Facts attached to each image

- The list includes **FrameID, Timestamp, LineStatusAll, ExposureTime, Gain, OffsetX, OffsetY** and, on newer versions, TriggerID and CounterValue (manual V2.6, p. 81). This model's own sheet lists FrameID and LineStatusAll (search text). neoAPI 1.5.0 carries the same names (its headers).
- The frame counter is 32-bit and made in hardware. The timestamp is 64-bit in steps of 8 ns (sister sheet), taken at the start of the image (manual V1.1).
- **The catch:** LineStatusAll "returns the current status of all available Line signals **at time of polling**". Nothing says when polling happens. If it is at readout and not at exposure start, the barcode could be off by one image. That is harmless if it is always the same, and harmful if it wanders. **Ask, then test** (§9).
- **Two fallbacks, both good:**
  - The camera can report each rising and falling edge of an input line as a timed event (sister sheet). At barcode speeds that replaces the per-image state.
  - The sync box already makes the barcode and times the camera's exposure pulses. With a frame number in each image and no missing frames, images can be matched to the box's clock without the per-image state.

### 3.2 Rate and exposure

- Full image: 1578/s at [the dealer](https://eltra-trade.com/products/baumer-vlxt-06mi) and [the 2020 sheet](https://www.1stvision.com/cameras/Baumer/dataman/Baumer_VLXT-06M.I.pdf); 1609/s in the March 2024 sheet (search text, [media.baumer.com](https://media.baumer.com/mamfile_2151211.pdf)). The manual's table gives 1578 for both memory and interface (p. 17).
- The sensor itself: 1594.7/s at 8 bits, **1449.7 at 10 bits**, 941.4 at 12 bits ([Sony sheet](https://www.1stvision.com/cameras/sensor_specs/IMX426.pdf)). **So 1000/s works at 8 or 10 bits, not at 12.**
- Exposure may overlap readout, and a new trigger is accepted as soon as the last exposure ends (manual V2.6, pp. 60-63). At 1000/s that leaves **about 0.95 ms of exposure** (ARITHMETIC). At 500/s, about 1.95 ms.
- 10-bit output without packing is 992 MB/s per camera, 7.9 Gb/s: it fits the cable but doubles the disk. Plan on 8-bit output.

### 3.3 Trigger and the two cameras together

- The delay from trigger to exposure is fixed: 29 µs at 8 bits and 30 at 10 bits (this model, search text), 32.8 µs on the sister. **Jitter is not published.**
- Wire one pulse to both cameras. The difference between them is then the difference between two input circuits and two sensor clocks, microseconds at most (INFERENCE). A sensor that can start only on a row boundary would add up to about 1 µs here (ARITHMETIC: 0.63 ms / 620 rows).
- The cameras report skipped triggers (TriggerSkipped, search text). Record that event.
- Network time (IEEE 1588) is supported, within 1 µs of the master (manual V2.6, p. 198). It is useful for putting both cameras on one clock. It does not replace the pulse.

### 3.4 Electrical levels: the one real mismatch

| Signal | Camera | Our sync box | Result |
|---|---|---|---|
| Trigger in, barcode in | isolated; **0-4.5 V is low, 11-30 V is high**, 3-10 mA, pulse 2 µs or longer (manual p. 115; sister sheet; this model, search text) | 5 V | **Does not work directly.** 5 V falls in the undefined gap |
| Exposure out | isolated, needs its own 12-48 V supply; switches in under 0.2 µs; flash output within 1 µs of exposure (sister sheet) | input with 1 kΩ pull-up to 5 V, clamped at 5 V, 2.5 V threshold, times the falling edge | Works only in the right mode |

- **Inputs:** build a 5 V to 24 V driver for two signals, each feeding both cameras (two inputs at up to 10 mA, so 20 mA per signal). This uses **both inputs of each camera**. No input is left over.
  Cheap ready-made relay-type converters can be too slow: some list 20 or 80 kHz (search text). An ordinary MOSFET gate-driver chip run at 12-15 V is simpler and switches well under 1 µs (INFERENCE).
- **Output:** the mode can be TriState, PushPull, OpenDrain or OpenSource, and the default is OpenSource with no source (sister sheet). **OpenDrain** should suit the sync box as it stands: the line is pulled to 5 V by the box, and the camera pulls it low during exposure, so the falling edge marks the start (INFERENCE).
  **PushPull or OpenSource would push 12-24 V into a 5 V input.** Put an isolator or divider in the cable, so that a wrong setting cannot damage the box.
- Image data use an M12 8-pin X-coded plug; power and signals use an M12 12-pin A-coded plug ([2020 sheet](https://www.1stvision.com/cameras/Baumer/dataman/Baumer_VLXT-06M.I.pdf)).

### 3.5 Moving the window while running

- The manual marks several settings as "camera must be stopped", and OffsetX and OffsetY carry no such note. So they probably move live (INFERENCE). Steps are 32 pixels across and 4 down (V1.1, family). How long a move takes, and which image is the first at the new place, is not published. The sequencer can also step through offsets.
- **It matters less than feared.** At 0.3× the whole image covers about 24 × 18.6 mm. A 12 × 14 mm window can then move about ±6 mm across and ±2.3 mm down inside the full image (ARITHMETIC). At 1000/s the whole image fits, so the window can be cut in software.

## 4. Image quality

> **CORRECTION, 2026-12-12.** The mono IMX426's own value is now known: about 20-21% at 850 nm (Emergent HB-500-S data sheet, page 4). "About 19% on the sister sensor" below is close and superseded. Order the mono version: Teledyne's color IMX425 camera reads 0 at 850 nm. Details at the top of [the camera study](2026-12-12-cameras.md).

### 4.1 Published figures

| | Baumer VLXT-06M.I, measured by Baumer | Teledyne 17S7, sister sensor IMX425 |
|---|---|---|
| Mode | one mode printed, gain 1, 12 bits, 536 nm | low gain / **high gain** |
| Dark noise | **22.18 e-** | 22.99 / **4.69 e-** |
| Full well | 100,574 e- | 98,654 / 19,557 e- |
| Peak QE | 73.3% at 536 nm | about 19% at 850 nm and 7% at 940 nm (read off a curve, camera study) |
| Source | [EMVA sheet, 2020](https://www.argocorp.com/software/DL/Baumer/common/DL_file/document/VLX/EMVA1288/EMVA_VLXT-06M.I_CID_012001_External.pdf) | [EMVA page](https://softwareservices.flir.com/BFS-U3-17S7/latest/EMVA/EMVA.html) |

- Uneven response is small on Baumer's sheet: dark offsets 1.26 e-, gain differences 0.45%, linearity within 0.7%.
- **The Baumer figure matches the low-gain mode almost exactly, so it is not the camera's best.** Baumer's launch notice of 10 March 2020 for "six new LXT cameras with resolutions from 0.5 to 7.1 megapixels" describes a **Dual Conversion Gain** feature: "High" is for "low light intensity or short exposure times" ([copy of the notice](https://www.edge-ai-vision.com/?p=25016)).
  neoAPI 1.6.0 has a setting, `HighConversionGainEnable`: "Enables the high conversion gain mode inside the sensor". This camera is the only 0.5-megapixel LXT I found, so it should have it (INFERENCE). **Still unknown: its noise in that mode, and its rate.**
- The same notice names **eye tracking** as a use for these cameras.

### 4.2 Will P4 be good enough at 1000/s?

> **CORRECTION, 2026-12-12: one pixel is about 12.5 arcmin here, not 7.** Seven holds at 16-17 µm per pixel. At this camera's 30 µm per pixel and 2.4 µm of P1 − P4 per arcmin (the spike's gain), one pixel is 30 ÷ 2.4 = 12.5 arcmin sideways, and about 15.3 up-down with the camera 35° below (ARITHMETIC). **Every figure in the table is about 1.8 times too good sideways** and 2.2 up-down. Corrected, sideways: 850 nm "dimmer" 0.25′ in low gain at +24 dB and 0.20′ in high gain; model brightness 0.18′ and 0.14′; 940 nm "dimmer" 0.52′ and 0.32′. **850 nm still passes the 0.39-0.44′ target in either mode, with a factor of about 1.5 in hand, not three** (the "dimmer" row, low gain, up-down 0.31′ against 0.44′). 940 nm "dimmer" in low gain does not pass on single samples.

ARITHMETIC: best possible precision of a fitted round spot, 1.1 pixels wide, with the light levels of the P10 noise model. It assumes 20 electrons per model step, P4 peaking at 1800 electrons at 500/s under 940 nm, half that at 1000/s, and 2.5 times more at 850 nm. One pixel is about 7 arcmin. "Dimmer" scales P4 to the real recording (48/76).

| At 1000/s, per sample | No gain, 8 bits | Low-gain mode, gain +24 dB | High-gain mode, if like the sister |
|---|---|---|---|
| 940 nm, model brightness | 0.75′ | 0.19′ | 0.13′ |
| 940 nm, dimmer | 1.18′ | 0.29′ | 0.18′ |
| **850 nm, model brightness** | 0.31′ | **0.10′** | **0.08′** |
| **850 nm, dimmer** | 0.48′ | **0.14′** | **0.11′** |
| 850 nm, one tenth as bright | 2.98′ | 0.72′ | 0.46′ |

- **Target: 0.39-0.44′, the published tracker's noise.** Passed at 850 nm in either mode, with a factor of three or so in hand. Real images (uneven spots, moving eyes, lens blur) will use some of that.
- **Never run it at gain 1 in 8 bits.** One step is then about 400 electrons and drowns P4.
- **The quiet mode is an advantage, not a condition for buying.** It matters if P4 turns out much dimmer than the model.
- The 850 nm light must stay under the 100 W/m² limit on average, shared by both lamps (camera study §3).

### 4.3 Artifacts

- Light leaking in during storage ("parasitic light sensitivity") matters because P1 is far brighter than P4. Sony calls it "low" and gives no number ([Sony sheet](https://www.1stvision.com/cameras/sensor_specs/IMX426.pdf)). No published value was found. **Test it** (§9, test 9).
- No report of column noise or of changes with the window size was found for this model. That is an absence of evidence, not a clean record.
- Sony recommends a lens of f/2.8 or slower for this sensor (same sheet). A faster lens gains less than its number promises.

## 5. Network and PC

- **Use a two-port 10 GbE copper card, one port per camera, and no switch.** Each camera fills half its own cable: 496 MB/s of at most about 1,240 (ARITHMETIC). With two cameras on one port through a switch, 0.99 GB/s would leave little room for bursts.
- **Card:** Intel X710-T2L, about €205 without VAT to [€289](https://eu.shi.com/product/38257781/Intel-Ethernet-Network-Adapter-X710-T2L), or X550-T2, about [€115](https://www.de.shi.com/product/31915644/Intel-Ethernet-Converged-Network-Adapter-X550-T2) (both search text). The public VLXT recorder uses the X550. No card recommended by Baumer was found. Seller descriptions of the X710-T2L disagree about its sockets; the copper (RJ45) version is the one to buy.
- **Settings:** packets of about 9,000 bytes, receive memory of 67,108,864 bytes (Baumer's own figure in the neoAPI README), receive queues and the capture thread fixed to their own CPU cores, sleep states off ([tuning notes from another maker](https://www.1stvision.com/cameras/IDS/IDS-manuals/en/operate-10gige-hints-linux.html)). That gives about 55,000 packets/s per camera (ARITHMETIC).
- **Kernel bypass:** neoAPI uses ordinary Linux sockets for this camera (read from the library). Its changelog also lists Rivermax (NVIDIA cards) and RDMA, the second for other camera models. Start with sockets. Bypass is a later option if the tests fail.
- **Delay.** No published figure for this camera. ARITHMETIC: reading the sensor takes 0.63 ms (search text) and sending one image takes 0.40 ms, which may overlap. So expect **0.7 to 1.2 ms from the end of exposure to a complete image in memory**.
  For scale, another maker measured 70 µs on top of the cable time on Linux, with ±15 µs jitter, using kernel-bypass cards ([Emergent](https://emergentvisiontec.com/10-and-25gige-faqs/)). Their claim, their setup.
- **Lost packets:** the camera keeps images in 1,024 MB of memory and sends packets again on request ([dealer](https://eltra-trade.com/products/baumer-vlxt-06mi), manual V1.1). A resend delays an image. It should show up as delay and not as loss, unless it runs out of time.
- **Disk:** 0.99 GB/s for both, 3.6 TB per hour (ARITHMETIC). A Samsung 990 PRO holds about 1.4 GB/s after its fast cache fills ([2 TB model](https://www.tomshardware.com/reviews/samsung-990-pro-ssd-review/2), search text; the 4 TB model is not stated). Use **one drive per camera**. Recording for hours also needs somewhere to copy to: 4 TB lasts 1.1 hours.
- **Power is separate.** The cable carries none (sister sheet: "Power over Ethernet NA"). The camera needs 19.2-28.8 V, about 11.1 W ([dealer](https://eltra-trade.com/products/baumer-vlxt-06mi)), plus a 12-48 V feed for its outputs. One good 24 V, 60 W supply does all of it.
- **Cable length:** the card is specified to 100 m on Cat 6A ([Intel](https://www.intel.com/content/www/us/en/products/sku/189463/intel-ethernet-network-adapter-x710t2l/specifications.html), search text). Ours would be 5 m.
- **Near Neuropixels:** no published data were found for this camera. The signals are isolated and the data cable is transformer-coupled. The risks are the 24 V supply and the metal body touching the rig's ground (INFERENCE). Use a medical-grade or linear supply, mount the cameras on plastic, and test (§9, test 10).

## 6. Mechanics and lens

- **Body:** 60 × 60 × 99.7 mm, 485 g, C-mount ([dealer](https://eltra-trade.com/products/baumer-vlxt-06mi), which also says 0.65 kg elsewhere on the page). No fan, so no fan noise or shake.
- **Heat:** 11 W. Baumer asks for extra cooling above 26 °C room temperature on the sister model, and recording stops at 69 °C inside (manual V2.6, p. 29). Baumer's own sample sat at 39.6 °C in a 26.9 °C room, at only 10 images/s (EMVA sheet). **Bolt it to a metal plate** with a thin insulating sheet, and leave air around it. The front, near the subject's face, will be warm.
- **Motor slide:** the planned rail carries 2.5 kg flat but **1 kg upright** (motor study). Camera plus lens is perhaps 0.8-1.0 kg (ESTIMATE; the lens weight was not found). **Keep the slide flat, or choose a stronger one.**
- **Lens at 0.27-0.3×** (thin-lens ARITHMETIC; distance from the eye to the sensor side of the lens, roughly):

| Distance, eye to lens | 100 mm lens gives | For 0.3× you would need |
|---|---|---|
| 43 cm | 0.30× | 100 mm |
| 45 cm | 0.29× | 104 mm |
| 50 cm | 0.25× | 115 mm |
| 57 cm | 0.21× | 132 mm |

- **Pick: Edmund 100 mm C VIS-NIR, #27-555**, $760, f/2.8-22, coated for 425-1000 nm, which covers 850 (S0 §7; price confirmed in search text, [page](https://www.edmundoptics.com/p/100mm-c-vis-nir-series-fixed-focal-length-lens/53829/)). Its nearest focus is 750 mm, so it needs **about 15 mm of extension rings**. Sharpness that close is outside its specification: UNVERIFIED, test it.
  It is made for 4/3" sensors, far larger than this one (7.2 × 5.6 mm), so the corners are safe.
- **Depth in focus at 0.3×**, one-pixel blur: ±0.36 mm at f/2.8, ±0.52 at f/4, ±1.04 at f/8 (ARITHMETIC). Plan on f/4-5.6, and spend the 850 nm gain there. For people, the focus motor or a firm headrest is needed at any of these.
- **Filter:** the 940 nm filters already chosen block 850 nm. Replacement: MidOpt BN850/46, M46 thread, 52 nm wide, 90% ([Stemmer](https://www.stemmer-imaging.com/es/midopt-fil-bn85046)); about €209 (search text). The 850 nm behavior lamps would then leak in. They must change wavelength or be switched off.

## 7. Supply

- **Price:** €1,940.41 each without VAT and delivery, "not final", listed as new, 3-6 weeks, and due to rise after 15 December ([dealer](https://eltra-trade.com/products/baumer-vlxt-06mi)). A minimum order applies. No second dealer with a public price was found. Ask Baumer's own sales office for a quote too, and use the dealer's price as the benchmark.
- **Returns:** requests within 14 days of delivery; "unused, in like-new condition", original packing, a return number, and possibly a 10% fee. Faulty units go through the maker's warranty ([policy](https://eltra-trade.com/return-and-refund-policy)). The warranty's length is not given. Opening the camera voids it (manual V1.1). **Fourteen days is too short for our tests unless someone agrees to more.**
- **Is the camera current?** No discontinuation notice was found, and the May 2025 manual still lists it (search text). One cached Baumer page says "available on request". In November 2026 the Aravis author was testing one.
- **Is the sensor current?** Distributor FRAMOS marks the IMX426 "End of life", points to the IMX900, and says it no longer sells sensors as parts; a sister company does ([page](https://framos.com/products/sensors/area-sensors/imx426llj-c-21026/)). Its IMX425 page is marked the same way (search text).
  This may be about FRAMOS's own catalog and not Sony's production (INFERENCE). **It matters for other labs who would build our design.** The small camera interface is the protection. Buying one spare camera is the stronger one.
- **Loan units:** none advertised. Ask (§9.3).
- **Buying from the EU in 2027:** the dealer ships within the EU, so there is no customs step for a buyer there. VAT and supplier registration are for the buyer's purchasing office.

## 8. Rivals

| Camera | Price | 1000/s, full eye | Noise | Signals | Against it |
|---|---|---|---|---|---|
| **Baumer VLXT-06M.I** | €1,940 | 1578-1609 | 22 e-, quiet mode expected | 11-30 V in, isolated out, line state per image | 24 V driver; sensor status |
| [Emergent HR-500-S](https://emergentvisiontec.com/products/hr-10gige-cameras-rdma-area-scan/hr-500-s/), same sensor | quote only | 1586 at 8 bits | prints 2.5 e-, mode not said | 3 in, 3 out | Larger body (97 × 66 × 52 mm); own software; [another Emergent model never gave images through Aravis](https://github.com/AravisProject/aravis/issues/467) |
| [Daheng MARS-170-662GTM](https://va-imaging.com/products/mars-170-662gtm-imx425-1600x1104-662fps-1-1-global-shutter-cmos-mono), IMX425 | €1,677 (search text); $2,453 seen earlier | at most about 1,180 at 620 rows (ARITHMETIC from 662 at 1104; ask) | not published | 1 isolated in, 1 isolated out, 1 either way; 12-24 V supply ([sheet](https://botlayfhfqdxxglvugdu.supabase.co/storage/v1/object/public/downloads/datasheet/1757666094193-20827460-MARS-170-662GTMC-Datasheet-EN_V25.02.26.pdf)) | Sheet lists Windows 10 only and **no line state per image** |
| Blackfly BFS-U3-04S2M-CS | $361 | no: 522, or about 211-240 rows at 1000 | 3.7 e- | known, 3.3-5 V | Fails the 1000/s whole-eye requirement; the best $361 spare |

- XIMEA's IMX426 camera reaches 761/s ([page](https://ximea.com/en/products/xilab-application-specific-custom-oem/3rd-generation-sony-cmos-pregius-based-cameras/sony-imx426-mono-scientific-grade-camera), search text) and IDS's U3-31A2SE 738/s ([page](https://en.ids-imaging.com/store/u3-31a2se-rev-1-2.html), search text). Both are too slow.
- **No rival is clearly better, so do not switch.** Ask Emergent for a quote as the fallback. Its printed noise is better and it takes the same lens. It wins only if Baumer says the quiet mode is missing or slow **and** P4 proves dim.

## 9. Before and after the order

### 9.1 Cost of a working pair (without VAT and shipping)

| Item | Cost | Basis |
|---|---|---|
| 2 cameras | €3,880.82 | dealer page |
| Two-port 10 GbE card | €289 | X710-T2L, search text |
| 2 data cables, M12-X to RJ45, 5 m | €142 | [€70.99 each](https://aio.lv/en/product--inline-40605--10887582.md) with VAT, search text |
| 2 power-and-signal cables, M12 12-pin | €120 | ESTIMATE |
| 24 V supply | €50 | ESTIMATE; more if medical grade |
| 5 V to 24 V driver and output isolation | €75 | ESTIMATE; ready-made boxes $69-89 (search text) |
| 2 lenses, 100 mm | €1,322 | 2 × $760, at an assumed $1.15 per euro |
| Extension rings, 3 × 5 mm for each | €173 | 6 × $33.25 (S0 §7), same rate |
| 2 filters, 850 nm | €418 | 2 × €209, search text |
| **Total** | **about €6,470** | ARITHMETIC |

- **Not included:** the tracker PC, lamps, motors, a second 4 TB drive (about $1,100). **Optional:** a Blackfly pair with its USB card, $870; a spare camera, €1,940.
- The lenses, rings and filters replace those in S0's list. They are not all extra.

### 9.2 Acceptance tests, in order

Pass numbers are proposals from our needs, not the maker's promises. Stop and ask for a return at the first failure in 1-5. Keep all packing. Do tests 1-5 in the first three days.

| # | Test | Pass |
|---|---|---|
| 1 | **Inventory and levels**, before connecting the sync box. List all settings from Linux with neoAPI. Scope the exposure output into a 1 kΩ pull-up to 5 V | `HighConversionGainEnable` present and writable; FrameID, Timestamp and LineStatusAll can be switched on; 10-bit converter with 8-bit output; output never above 5.5 V in OpenDrain |
| 2 | **Rate and loss.** Both cameras, one 1000/s pulse, 800×620, 8 bits, 0.95 ms exposure, quiet mode on. One hour, then eight | Every trigger gives one image: **0 missing frame numbers of 3,600,000 per camera**, 0 skipped triggers. Eight hours: the same |
| 3 | **Noise at 850 nm**, 1000/s. Dark and flat images, then a still glass bead lit to P4's expected brightness, 10,000 images | Quiet mode **6 e- or less** (otherwise 23 or less, at +24 dB). Bead position SD **0.032 pixel or less** (about 0.4′ sideways) on each axis. *(Corrected 2026-12-12 from 0.055, which is 0.4′ only at 7 arcmin per pixel; see §4.2)* |
| 4 | **Line state.** Square wave on the barcode input, its edge stepped through the frame period in 20 µs steps | The switch-over always falls at the same phase, within 50 µs; 0 wrong states in 100,000 images away from the edge |
| 5 | **Together.** Both exposure outputs on a scope, 10,000 pulses; then one flash of 5 µs seen by both | Difference 5 µs or less, jitter 2 µs or less; the flash always lands in the same frame number on both |
| 6 | **Delay.** LED pulse at a known time to the image in our program, 100,000 images, while recording | Median 1.5 ms or less after the exposure ends; 99.99% within 0.5 ms of the median |
| 7 | **Recording.** Both cameras raw to two drives until the drives are full | 0 missing images; checksums match |
| 8 | **Heat.** Eight hours at 1000/s, on the real mount, warmest room | Inside 60 °C or less (it stops at 69); bead position drift 0.1 pixel or less after the first hour |
| 9 | **Bright P1.** Bead as in test 3, with a second spot 1,000 times brighter 20-100 pixels away, switched on and off | P4 position shifts 0.03 pixel or less; background beside P4 rises 2 counts or less |
| 10 | **Neuropixels.** Record in saline with the cameras off, on, and streaming | No added line in the spectrum; noise rises 5% or less |
| 11 | **Window move**, while running at 1000/s, 1,000 moves | 0 lost images; the new offset is reported in the right image, within 2 images. Not a reason to return |
| 12 | **Aravis** repeats test 2 for one hour | The same. Not a reason to return |

### 9.3 Questions, ready to send

**To Baumer** (or the dealer, to forward):

> We are considering two VLXT-06M.I cameras (art. 11701258) for a continuous 1000 frames/s application at 850 nm, hardware-triggered, under Linux.
> 1. Does the VLXT-06M.I offer High Conversion Gain (Dual Conversion Gain)? In that mode, what are the dark noise and the saturation capacity, and what is the maximum triggered frame rate at 800 × 620 with 8-bit and 10-bit A/D conversion?
> 2. At 1000 triggers/s, full frame, 8 bit, overlapped readout: what is the longest exposure time without skipped triggers? What are the trigger delay and its jitter?
> 3. At what instant is the chunk value LineStatusAll sampled: start of exposure, end of exposure, or readout? Is it constant from frame to frame?
> 4. Can one input line trigger the camera while the second is reported in LineStatusAll and by rising and falling edge events?
> 5. Please confirm the input thresholds (0-4.5 V low, 11-30 V high). Can a 5 V signal be used in any configuration? Can an output run in OpenDrain mode into an external pull-up to 5 V?
> 6. Can OffsetX and OffsetY be changed while streaming? From which frame does the new value apply, and what are the step sizes?
> 7. What is the typical delay from the end of exposure to the last packet leaving the camera?
> 8. What is the quantum efficiency at 850 nm and 940 nm, and the parasitic light sensitivity?
> 9. Which Linux distributions and kernels does neoAPI 1.6 support? Which 10 GbE cards do you recommend for two cameras at 500 MB/s each? May we ship neoAPI with open-source software?
> 10. Is the VLXT-06M.I in active production? Is the Sony IMX426 subject to a discontinuation notice? Until when will you supply and repair this camera, and what is the planned successor?
> 11. Is a loan or evaluation unit available for four weeks? What are the current firmware version and the warranty period?
> 12. Please send the current technical data sheet, the EMVA 1288 report for each gain mode, and quotes for the matching power/I-O and data cables.

**To the dealer:**

> 1. Please quote two VLXT-06M.I, new, with delivery in the EU, valid into 2027. What is the minimum order? What price applies after 15 December?
> 2. May we power on and test the cameras for 30 days and return them if they miss their published specification (1578 frames/s triggered, per-frame line status, high conversion gain mode)? Would the 10% fee apply? Please confirm in writing.
> 3. What warranty applies, for how long, and who handles it?
> 4. Are the units factory-sealed, with which production date and firmware version? Do you supply the M12 12-pin and M12 X-coded cables?

**Do not order until** Baumer 1, 2, 3 and 10 and dealer 2 are answered. If question 1 comes back "no high-gain mode", the camera is still usable by the arithmetic in §4.2. Ask Emergent for a quote before deciding.

## 10. What I could not settle

- Noise and rate of this camera in the quiet mode; jitter of the trigger; instant of the line reading; QE at 850 nm for this model; light leakage in storage.
- Any published run of this camera at 1000/s for hours on Linux, with either library.
- Baumer's own pages (403 to automated reading): current data sheet, newest manual, official neoAPI release dates.
- Daheng's own frame rate at 620 rows, its Linux support and its price page (the shop limited automated reading).
- The weight of the 100 mm lens, and its sharpness at 45 cm.
- Whether OpenIris opens an 800×620 8-bit video made by us.
