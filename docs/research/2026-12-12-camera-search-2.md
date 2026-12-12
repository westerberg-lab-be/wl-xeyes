# Second camera search: does anything beat the Baumer VLXT-06M.I?

Written 2026-12-12; every web page was read that day. Nothing was bought, measured or asked of anyone. Clean-room: no OpenIris material was opened.
**(search text)** = a search engine's extract, because the page refused a direct read or no direct read was made: re-read before ordering. **ARITHMETIC**, **INFERENCE**, **ESTIMATE**, **UNVERIFIED** mean what they say.
"Diligence" = [2026-12-12-camera-diligence.md](2026-12-12-camera-diligence.md). Euros at $1.15, as there. Prices exclude VAT and delivery.

## Verdict

**Keep the Baumer VLXT-06M.I. Nothing found is clearly better.**

- It is the only camera found that has a public price under €2,500, shows the whole eye at 1000/s, has real speed in hand (about 1,580/s), and saves the line state with each image.
- **One rival is close enough to be the named fallback: a pair of Basler boA1936-400cm on one Euresys card.** It is cheaper, quieter on published figures, and takes our 5 V signals directly. It only just reaches 1000/s, and that rate is worked out here, not published.
- **Switch to it only if Baumer answers badly:** no quiet mode on the VLXT-06M.I, or a real stop date for the sensor.
- **Add one line to the e-mail already drafted for Baumer:** ask for the price of the **VLXT-28M.I**, and its rate at 1920 × 560. Same maker, body and software; its published noise is 5.6 electrons, against 22.2. This need not hold up the order.

### The PI's question: "is there a newer version of the sensor if this one is eol?"

**Yes, there is a newer fast family, the Sony IMX925 and IMX926. It is not a like-for-like replacement, and today its cameras are too big, too hot and quote-only.** And:

- **Sony has not been shown to have ended the IMX426.** Sony's own page still says 9.0 µm models "are available (IMX425/426/432/433)" (§3).
- **The IMX900, which the distributor points to, is no use here.** It allows about 190 rows at 1000/s, 0.4 mm of sensor.
- If the IMX426 did end, the practical replacement today is the **IMX421**: same Sony generation, half the pixel width, sold by at least six makers.

## 1. Comparison

> **CORRECTION, 2026-12-12 (read after this search).** (1) The mono IMX426 reads about 20-21% at 850 nm, off Emergent's HB-500-S data sheet, page 4. (2) Emergent's "2.5 printed" is no shown advantage: its well, range and signal-to-noise ratio match the sensor's low-gain mode, about 23 electrons (INFERENCE). Expect the Baumer's figures from it. (3) Whatever is ordered must be mono, with no infrared-blocking filter. Details at the top of [the camera study](2026-12-12-cameras.md). (4) **Gpixel GSPRINT4502 (Emergent HZ-2000-G) is ruled out:** about 10% at 850 nm off Emergent's curve, half the IMX426; 18 W, 750 g, a 100-gigabit card, quote only.

"Rows at 1000/s" is for 8-bit conversion. The IMX426 and Optronis rows come from a published full-image rate above 1000, and the Blackfly's from the first study; the others are ARITHMETIC from §2 unless marked. "Eye" is the height seen at the pixel scale given.

| Camera | Sensor, pixel | Rows at 1000/s | Noise, e- | QE at 850 nm | Interface, card for the pair | Line state with each image | Linux, license | Body; weight | Price each | Status |
|---|---|---|---|---|---|---|---|---|---|---|
| **Baumer VLXT-06M.I** (standard) | IMX426, 9 µm | **all 620; tops out at 1,578** (18.6 mm at 30 µm) | 22.2 printed; about 4.7 expected in quiet mode, UNVERIFIED | about 19% (sister sensor) | 10 GigE, €289 | yes; instant unknown | yes; free to pass on; open library too | 60×60×100; 485 g | €1,940 | listed; sensor status open |
| **Basler boA1936-400cm** + Euresys Duo | IMX421, 4.5 µm | **about 545-555** (18.5 mm at 34 µm) | 2.65 quiet / 6.0 (sister camera) | **about 22%** | CXP-12, one cable each; **one card, €1,061** | **yes, by the card, at a known instant** | yes; closed, needs a kernel driver | 45×80×80; 436 g | **€1,219** (search text); $1,399 | on sale, about 3 weeks (search text) |
| **Baumer VLXT-28M.I** | IMX421 | about 555 | **5.64 printed** (search text) | about 22% | 10 GigE, €289 | as the 06M.I (INFERENCE) | as the 06M.I | same body | quote only | sheet says "available" (2020) |
| Daheng MARS-280-409GTM | IMX421 | about 545 | not published; sensor as above | about 22% | 10 GigE, €289 | **none documented** | manual names Linux, details only for Windows | 74×74×53; 468 g | **€1,354** (search text) | on sale (search text) |
| Allied Vision fxo425MCX12-2C | IMX425, 9 µm | about 690 | 4.7 / 23 (sister) | about 19% | CXP-12, two cables each; four-port card about €1,917 | yes, by the card | as Basler's card | **73×50×50; 240 g** | $2,438, **North America only** | Available |
| Allied Vision fxo421MCX12-2C | IMX421 | about 555 | as Basler | about 22% | same | same | same | 73×50×50; 240 g | $2,013, North America only | Available |
| Daheng MARS-170-662GTM | IMX425 | about 690 | not published | about 19% | 10 GigE, €289 | none documented | as above | 74×74×53; 470 g | €1,677 (search text) | on sale (search text) |
| Emergent HR-500-S / HB-500-S | IMX426 | all 620; 1,586 | 2.5 printed | about 19% | 10 / 25 GigE | not read | yes; own software | 97×66×52 | quote only | listed |
| Basler boA2448-250cm | IMX537, 2.74 µm | about 400-420 (14 mm at 34 µm) | 2.5 (sister) | about 16% | CXP-12, €1,061 | by the card | as Basler | 45×80×80; 442 g | $1,699 | on sale |
| **Allied Vision fxo925M100GE / fxo926M100GE** | **IMX925 / 926, 2.74 µm** | **about 1,900-2,000** (18 mm at 9 µm) | 6.1 (Emergent, mode not said) | **about 31%** (sister curve) | 100 GigE; card not priced | not read | not read | 101×58×58; 450 g; **26-28 W with a fan** | quote only | Available |
| Optronis Cyclone-2-2000 | 2 MP | all 1,080; 2,166/s | not read | ">45% at 550 nm" only | CXP, two or more cables | by the card | not read | not read | **€4,860** (color, search text) | listed |
| Blackfly BFS-U3-04S2M | IMX287, 6.9 µm | about 211-240 | 3.7 | 16% | USB3 | yes | yes | small | $361 | **In Production** |

**Sources.** Baumer 06M: diligence. Basler: [1936 manual page](https://docs.baslerweb.com/boa1936-400cm), [2448 manual page](https://docs.baslerweb.com/boa2448-250cm), [US dealer, 1936](https://machinevisionstore.com/catalog/details/35029), [US dealer, 2448](https://machinevisionstore.com/catalog/details/35030), [Basler shop, €1,219](https://www.baslerweb.com/it-it/shop/boa1936-400cm) (search text).
Cards: [Coaxlink Duo, €1,061](https://www.stemmer-imaging.com/en/euresys-coaxlink-duo-cxp12) and [Quad, $2,204](https://graftek.com/?p=2468) (both search text). Baumer 28M: [2020 sheet](https://www.1stvision.com/cameras/Baumer/dataman/Baumer_VLXT-28M.I.pdf), [noise](https://media.baumer.com/mamfile_2085471.pdf) (search text).
Daheng: [manual V1.0.11](https://hs.va-imaging.com/hubfs/Supportshare/Documentation/MARS%2010GigE%20Cameras%20User%20Manual_V1.0.11.pdf), [280 price](https://va-imaging.com/products/10gige-vision-camera-3mp-monochrome-sony-imx421-mars-280-409gtm), [170 price](https://va-imaging.com/products/mars-170-662gtm-imx425-1600x1104-662fps-1-1-global-shutter-cmos-mono) (prices search text).
Allied Vision: [fxo425 sheet](https://www.alliedvision.com/pdf/datasheet/2177), [its dealer](https://machinevisionstore.com/catalog/details/32697), [fxo421 sheet](https://www.alliedvision.com/pdf/datasheet/2175), [its dealer](https://machinevisionstore.com/catalog/details/32696), [fxo925 sheet](https://www.1stvision.com/cameras/AVT/dataman/fxo925M100GE_Datasheet.pdf), [fxo926](https://1stvision.com/cameras/models/Allied-Vision/fxo926C100GE%20-%20fxo926M100GE).
Emergent: [HR-500-S](https://emergentvisiontec.com/products/hr-10gige-cameras-rdma-area-scan/hr-500-s/), [HB-500-S](https://emergentvisiontec.com/products/bolt-hb-25gige-cameras-rdma-area-scan/hb-500-s/), [HZ-25000-SB](https://emergentvisiontec.com/products/zenith-hz-100gige-cameras-rdma-area-scan/hz-25000-sb/). [Optronis](https://www.stemmer-imaging.com/de/optronis-cpcyclone22000c) (search text). [Blackfly](https://www.teledynevisionsolutions.com/products/blackfly-s-usb3/?model=BFS-U3-04S2M-CS&vertical=machine%20vision&segment=iis).
Noise and QE from Teledyne's sister cameras (QE read off the curves, ±1 point): [IMX421](https://softwareservices.flir.com/BFS-U3-28S5/latest/EMVA/EMVA.html), [IMX425](https://softwareservices.flir.com/BFS-U3-17S7/latest/EMVA/EMVA.html), [IMX547, for the IMX537](https://softwareservices.flir.com/BFS-U3-50S4/latest/EMVA/EMVA.html).
IMX925 at 850 nm: 0.40 of peak on [this IMX936 curve](https://www.alliedvision.com/pdf/datasheet/2348), times Emergent's 78% peak (ARITHMETIC).

## 2. How the rows were worked out (ARITHMETIC)

Image time = (rows + a fixed overhead) × row time. The full-image rate comes from Sony or the maker. The overhead is fitted to Teledyne's published window tables for the same or a sister sensor.

| Sensor | Full-image rate, 8-bit | Overhead | Rows at 1000/s | At 10-bit |
|---|---|---|---|---|
| IMX421 | [409.2 at 1464](https://www.1stvision.com/cameras/sensor_specs/IMX421.pdf) | 73 rows ([table](https://softwareservices.flir.com/BFS-U3-28S5/latest/Model/spec.html)) | **556**; 543 from Basler's 401/s | about 500 |
| IMX425 | [662.1 at 1104](https://www.1stvision.com/cameras/sensor_specs/IMX425.pdf) | 131 ([table](https://softwareservices.flir.com/BFS-U3-17S7/latest/Model/spec.html)) | 687 | about 560 |
| IMX537 | 265 at 2064 (Emergent); Basler 255 at 10 bits | 170 ([table](https://softwareservices.flir.com/BFS-U3-50S4/latest/Model/spec.html), IMX547) | about 420 | about 400 |
| IMX925 | [442.7 at 4600](https://www.1stvision.com/cameras/sensor_specs/IMX925-AMJ_Flyer.pdf) | unknown; 0-170 tried | **1,940-2,040** | 1,700-1,810 |
| IMX926 | [660.8 at 3000](https://www.1stvision.com/cameras/sensor_specs/IMX926-AMJ_Flyer.pdf) | same | 1,900-1,980 | 1,650-1,770 |
| IMX900 | 120.9 at 1552 | none assumed | about 190 | less |

- **A second source for the IMX421.** Daheng's manual prints the row time, 1.574 µs at 8 bits. With an overhead of 92 rows it gives 543 rows and matches that camera's own 409/s. The manual prints 200 rows of overhead in that place, which would give only 435 rows but contradicts its own 409/s; its figures for the two cameras look swapped (INFERENCE). **So nobody has published a windowed rate for an IMX421 camera at 1000/s. Ask.**
- The rates are free-running. Triggered rates are UNVERIFIED for every camera here.

## 3. Is the sensor being ended?

| Evidence | Says | Supports |
|---|---|---|
| [Sony's global-shutter page](https://www.sony-semicon.com/en/products/is/industry/global-shutter.html) | "9.0μm models are available (IMX425/426/432/433)"; "6.9μm models are available (IMX287/297)"; the 4.5 µm series, which includes the IMX421, is in the lineup | **Best evidence: still offered.** The page is undated and gives no production status |
| [FRAMOS, IMX426](https://framos.com/products/sensors/area-sensors/imx426llj-c-21026/) | "End of life", and "FRAMOS no longer sells image sensors as components" | **FRAMOS's own exit from selling sensors.** Its pages for the IMX287, and even the new IMX925 and IMX926, now send the reader to the same IMX900 module. But its [IMX421 page](https://framos.com/products/sensors/area-sensors/imx421llj-c-21033/) carries no such mark, so the label is not proof either way. The IMX425 is marked the same way (search text) |
| [IDS U3-31A2SE](https://en.ids-imaging.com/store/u3-31a2se-rev-1-2.html), IMX426, USB3 | "The model has been discontinued", with a last-time-buy period, while its life-cycle field says "Series" (search text; IDS refuses direct reads) | One USB camera, and the page contradicts itself. The US shop says "Series" with no notice. The [IDS list](https://en.ids-imaging.com/discontinuation.html) shows the older "U3-3xxxSE Rev.1" ended 13 August 2024, last orders 15 January 2030: a hardware revision, not a sensor (INFERENCE) |
| IDS GV-51A2SE, IMX426, network version | In series: [sheet of 2 February 2025](https://www.1stvision.com/cameras/IDS/dataman/GV-51A2SE-M_Rev_4_2.pdf) (search text) | The same maker still sells the sensor. That would be odd if the sensor were ending |
| [Allied Vision U-052](https://www.alliedvision.com/en/products/alvium-configurator/alvium-1800-u/052/), IMX426; fxo425 and fxo421 | Status "Available" | Other makers still sell both sensors |
| [Macnica](https://www.macnica.com/americas/mai/en/products/semiconductors/sony-image-sensors/sony-imx426llj-c/), another Sony distributor | Lists the IMX426, "Request a Quote", no end notice | Same |

**Reading:** no Sony or camera-maker notice was found for the IMX426, IMX425, IMX421 or IMX287. The sensor is old (2018 generation) and has no announced successor of its size. **"Not shown to be ending" is the strongest honest statement; only Baumer or Sony can confirm it.** Keep that question in the e-mail, and consider one spare camera.
**IMX287:** the $361 Blackfly is marked "In Production", four weeks or less. Hikrobot's [late-2025 catalog](https://ik.imagekit.io/4gajff5ct/wp-content/uploads/2026/01/Machine-Vision-Standard-Product-Catalog_2025Q4.pdf) also lists IMX287 cameras.

## 4. The ones that come closest

### 4.1 Basler boA1936-400cm, two on one Euresys Coaxlink Duo: the fallback

**Gains against the Baumer**
- **Cheaper:** about €5,180 for a working pair, against €6,470 (§5).
- **Quieter on published figures:** 2.65 electrons in the quiet mode and 6.0 in the other, measured by Teledyne on the same sensor. Basler's own figure was not found. The Baumer's 22.2 is the only figure published for it.
- **Takes our 5 V directly.** Its isolated input reads anything above 2.2 V as high, and its other two lines above 2.0 V. No 24 V driver. The output pulls low into an outside pull-up, as our sync box expects (INFERENCE).
- **The barcode state at a known instant.** The card attaches the state of its own input lines to each image, and that can be taken at the start of camera readout. Both are in the [July 2026 release notes](https://www.alliedvision.com/downloads/software/eGrabber_Driver/egrabber-release-notes-26.07.0.2220.pdf). Baumer does not say when it reads its lines.
- **One card drives both cameras**, from one trigger, and can power them through the data cable.

**Loses**
- **No speed in hand:** about 545-555 rows at 1000/s, worked out and not published. The Baumer does 620 rows and could go half as fast again. The view is 18.5 mm at 34 µm per pixel, exactly at our coarsest limit. For finer pixels the view shrinks: at 30 µm, 16.5 mm.
- **8-bit conversion only.** At 10 bits it falls to about 500 rows (17 mm at 34 µm).
- **The camera itself adds no data to the image:** Basler states "Data Chunks feature not supported" ([page](https://docs.baslerweb.com/data-chunks)). Frame number and line state come from the card, so a Basler card may not do; UNVERIFIED.
- **A closed driver inside the Linux kernel**, to be rebuilt at kernel updates. The open library we planned as the second route covers network and USB cameras only ([Aravis](https://github.com/AravisProject/aravis)). License terms for passing the software on: not read.
- **No published test of this camera with this card** was found. Both follow the CoaXPress 2.0 standard. Basler's starter kit with this camera had a last-order date of 31 December 2025 (search text); the camera itself is still sold. Ask what that means.
- The body is 80 × 80 mm across, wider than the Baumer.

**Lens:** 50 mm instead of 100 mm, for the same view from the same distance (0.13× at 43 cm, ARITHMETIC). It must be opened twice as wide for the same light: f/2.8 where the 100 mm uses f/5.6. Depth in focus is then the same. Sony advises f/2.8 or slower for this sensor.

### 4.2 Baumer VLXT-28M.I: the easy substitute
- **Gains:** the IMX421's low noise with nothing to relearn: same software, body, network card and plug. 5.64 electrons is its printed, ordinary mode.
- **Loses:** the same lack of speed in hand, the same 24 V inputs, no public price.
- **Worth a quote** because it removes the biggest unknown, the missing noise figure, without changing maker.

### 4.3 Allied Vision fxo425MCX12-2C (the $2,438 one)
- **Gains:** smallest and lightest full-speed body found (half the Baumer's weight), about 690 rows and twice the width, line state through the card.
- **Loses:** money. Two cables per camera mean a four-port card, so the pair comes to about €8,550. The price is for North America only. It has the same noise question as the Baumer, and its sensor carries the same end-of-life mark at FRAMOS.

### Does the lower noise buy anything? (ARITHMETIC, the diligence file's light level)

Best possible precision of one P4 sample at 850 nm and 1000/s, in arcmin. My version of that file's model; it agrees with its table to about 0.01-0.02′.

> **CORRECTION, 2026-12-12.** That table took one pixel as 7 arcmin. At 30 µm per pixel it is 12.5 (Diligence §4.2), so the Baumer rows are about 1.8 times too good, and so, as far as I can tell, are the others (INFERENCE: same model). The ranking does not change.

| | Model brightness | Dimmer | One tenth |
|---|---|---|---|
| Baumer 06M.I, noisy mode, gain up | 0.10 | 0.14 | 0.67 |
| Baumer 06M.I, quiet mode if it exists, gain up | 0.07 | 0.09 | 0.30 |
| IMX421, either mode | 0.06 | 0.08 | 0.25-0.28 |
| IMX925 / 926 | 0.05-0.06 | 0.07-0.08 | 0.22-0.28 |

**All pass the 0.4′ target at normal brightness. The rivals' advantage matters only if P4 is very dim and the Baumer has no quiet mode.** That is why none is "clearly better".

## 5. Cost of a working pair (ARITHMETIC; same method as diligence §9.1)

| Item | Baumer 06M.I | Basler + Euresys | Daheng IMX421 | fxo425 |
|---|---|---|---|---|
| Cameras | €3,881 | €2,438 | €2,708 | €4,240 |
| Card | €289 | €1,061 | €289 | €1,917 |
| Data cables | €142 | €160 ESTIMATE | €30 ESTIMATE | €320 ESTIMATE |
| Signal cables | €120 | €80 ESTIMATE | €80 ESTIMATE | €80 ESTIMATE |
| Power supply | €50 | through the cable | €50 | through the cable |
| Level driver | €75 | none | none | €75 |
| Lenses | €1,322 | €966 | €966 | €1,322 |
| Extension rings | €173 | €60 ESTIMATE | €60 ESTIMATE | €173 |
| Filters | €418 | €418 | €418 | €418 |
| **Total** | **about €6,470** | **about €5,180** | **about €4,600** | **about €8,550** |

- 50 mm lens: Edmund #67-717, 425-1000 nm, €483 ([page](https://www.edmundoptics.de/p/50mm-c-series-vis-nir-fixed-focal-length-lens/22385/), search text). Its sharpness this close is UNVERIFIED.
- Basler's manual says a C-mount is included; the US dealer says lens mounts are sold separately. Allow for two.
- **The Daheng is cheapest, but its manual documents no line state and no frame counter saved with the image.** That loses a thing we strongly want.

## 6. The IMX925 family, in full

- **The earlier estimate of 1,300 rows is low.** At one row time of about 0.49 µs, 1000/s allows about **1,940-2,040 rows at 8 bits** and 1,700-1,810 at 10. That is 5.4 mm of sensor, about the same height as the whole IMX426, with three times finer pixels. ARITHMETIC: no maker publishes a windowed table.
- **A second way:** the sensor can merge 2 × 2 pixels as it reads. Sony gives 1,505/s at 2660 × 2300 (IMX925) and 2,374/s at 2060 × 1500 (IMX926), with 5.5 µm effective pixels. That would suit us very well. Allied Vision's and Emergent's pages do not say their cameras offer it: UNVERIFIED.
- **850 nm:** about 31%, against 19% for the Baumer. The best of the Sony sensors that are fast enough.
- **Why not now:** the fast versions were found only with 100-gigabit links, at 18-28 W, in bodies 73-101 mm long. Allied Vision's drawing shows a fan, and a fan on an eye-camera slide is a vibration risk (INFERENCE). Every price is on request. For scale, Basler's 20-megapixel camera of the older series costs [$4,019](https://machinevisionstore.com/catalog/details/35033), so under €2,500 is unlikely (INFERENCE).
- **The lower-power twins, IMX935 and IMX936:** a 4-cable camera, the fxo936MCX12-4C, is tiny (34 × 50 × 50 mm, 130 g, 9 W, no fan). From 339.6/s it would give about 900-1,000 rows at 1000/s, at 18 µm per pixel. Launched in May 2026 as ["available immediately"](https://www.alliedvision.com/en/company/news/view/allied-vision-launches-worlds-smallest-4-channel-coaxpress-12-camera-series-for-high-speed-imaging), yet its [sheet](https://www.alliedvision.com/pdf/datasheet/2348) today says **"Status: Deleted"**. Four cables per camera also mean one large card each. **The one to look at again in a year.**
- **In production?** The trade press reported the IMX925 in production in [March 2026](https://ymcinema.com/2026/03/24/sony-imx925-global-shutter-enters-production/) (search text).
- **Newer still:** IMX947 and IMX949, 5.48 µm, up to 811/s at 3,088 rows, so they pass 1000 easily. Samples in mid-2026 (search text), 100-gigabit only ([Emergent list](https://emergentvisiontec.com/llms.txt)), sensors 28-40 mm across. Far too much camera.
- **IMX900:** [120/s at 1552 rows](https://sony.mediaroom.com/2023-10-18-Sony-Semiconductor-Solutions-to-Launch-1-3-Type-Lens-Compatible,-3-2-Effective-Megapixel-Stacked-CMOS-Image-Sensor-with-Global-Shutter-for-Industrial-Use), about 40% at 850 nm (Basler; both search text). A fine low-speed sensor, perhaps for the behavior cameras, and **no use at 1000/s**.

## 7. Other sensors and camera types

| What | Verdict |
|---|---|
| **[Teledyne e2v Lince5M NIR](https://www.teledynevisionsolutions.com/lince5m-nir/)**, 5 µm, in production | **On paper the best sensor for us:** 35% at 850 nm and 990/s at 1280 × 1024. **No camera using it was found.** Watch it |
| Gpixel GSPRINT4502, 2 MP, 3,460/s, under 4 e- (search text) | Fast and fairly quiet. 850 nm not published. Emergent's is 100-gigabit; Daheng's reaches 1,938/s; no prices found |
| Luxima LUX1310: Photonfocus MV4 (934/s at full size), Optronis | About 25 e- (first study); no 850 nm figure. The only Photonfocus price found was $5,618, for the ultraviolet model (search text) |
| Gpixel GSPRINT4510: Emergent, Mikrotron | 1000/s at 10 MP. Large and costly; no need |
| OmniVision, ST, ams, onsemi | OmniVision and ST have strong 850-940 nm sensors, but 60-240/s (search text). No ams or onsemi part reaching 1000/s at our size was found |
| Hikrobot, IDS, XIMEA, JAI, Lucid | Nothing found at 1000/s with 420 rows or more. Hikrobot's catalog has no IMX425 or IMX426 and only a USB IMX421 (132/s). IDS and XIMEA IMX426 cameras reach 738-761/s (diligence). Lucid's fast 5 MP model reaches 205/s (search text), too slow when windowed. No JAI candidate turned up |
| **Event cameras** | **No.** They report only changes, so a still eye gives almost no signal unless the lamps blink, and they give no picture for pupil size, lids or torsion. The published 1000/s glint tracker reports error "under 1°" ([2022 paper](https://openaccess.thecvf.com/content/WACV2022/papers/Stoffregen_Event-Based_Kilohertz_Eye_Tracking_Using_Coded_Differential_Lighting_WACV_2022_paper.pdf), search text), while we need noise of 0.4 arcmin (not the same measure, but 150 times smaller). No event-camera work on P4 was found |
| **Cameras sold for eye tracking** | None at 1000/s as a plain camera. Chronos lists 500/s images at about 720 × 540, with faster tracking as a software option (search text). Makers of 1000-2000/s trackers sell whole systems |
| **Motion-analysis cameras** | Mostly record to their own memory and hand the pictures over later. Allied Vision's [SMR](https://www.alliedvision.com/pdf/datasheet/2440) does 2,517/s at 2 MP but weighs 1.2 kg. Too heavy for the slide, and not shown to stream live |

### Added 2026-12-12, after this search

- **Teledyne DALSA Falcon4-CLHS M2240 (FA-HM10-M2245): missed before. A candidate that fails on noise, unless Teledyne gives a measured figure at its 4x gain.**
  - For: 2240 × 1248 pixels of 12 µm, mono only; 1206/s at full size and 2358/s at 624 rows, 8 bits; about 22% at 850 nm (manual p. 9, read off the curve); 59 × 59 × 74.5 mm, under 321 g, about 10 W; two inputs; line status and a timestamp with every image; Linux through Teledyne's Sapera LT.
  - Against: it prints a well above 142,000 electrons and a range above 63 dB, which together mean **about 100 electrons of noise at base gain** (INFERENCE), against about 5 or 23 for the IMX426. It needs a Camera Link HS frame grabber and is quote only. Source: [manual, 2026-06-26](https://www.1stvision.com/cameras/dalsa/dataman/Falcon4-CLHS-Series-User-Manual.pdf), pp. 8-9, and the family data sheet.
- **Gpixel GSPRINT4502 (Emergent HZ-2000-G): ruled out.** About 10% at 850 nm, read off Emergent's data sheet (p. 4). At 3000/s each image would hold about a sixth of the P4 signal the IMX426 gets at 1000/s (ARITHMETIC). 18 W, 750 g, a 100-gigabit card, quote only.
- **Sony's sensor sold for 850 nm, the IMX900,** reads 38% there ([LUCID's measurement](https://thinklucid.com/tech-briefs/sony-imx900-cmos-sensor-benefits)), but stays out: 120/s at full size, about 190 rows at 1000/s. The IMX585 reads 47% but is a rolling shutter.
- **No camera on sale with the Lince5M NIR sensor** was found on a second look at Teledyne's page.

## 8. What could not be confirmed

- A published or measured 1000/s window for any IMX421, IMX425 or IMX925 camera. Basler's rate calculator was not readable.
- The Baumer 06M.I's noise in its quiet mode. Still the most important open question, and only Baumer can answer it.
- Sony's own production status for the IMX426, IMX425, IMX421 or IMX287. Sony gives no status field, and IDS's pages refuse direct reads.
- Basler's own noise figure, and Basler with the Euresys card under Linux. Both card prices, the Basler euro price and both Daheng prices are search text.
- Any price for the VLXT-28M.I, VLXT-17M.I, Emergent cameras, or any IMX925-family camera.
- Why Allied Vision marks the fxo935 and fxo936 "Deleted" (withdrawn, or renamed).
- Light leaking in during storage, for every sensor here. Sony says only "low".

## 9. What to add to the Baumer e-mail

> 13. Please also quote two VLXT-28M.I (art. 11700832). What is its maximum triggered frame rate at 1920 × 560 and 1280 × 560, 8-bit and 10-bit conversion, and its dark noise in each conversion-gain mode?

**If Baumer reports no quiet mode, or a stop date for the IMX426,** ask Basler for the boA1936-400cm's triggered rate at 1280 × 560 with 8-bit conversion, and Euresys whether that camera has been tested on the Coaxlink Duo under Linux.
