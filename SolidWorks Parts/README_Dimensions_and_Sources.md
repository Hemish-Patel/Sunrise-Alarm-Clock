# SolidWorks Parts — Enclosure CAD Library & Dimensions

All CAD files in this folder can be imported directly into SolidWorks (**File → Open**, file type **STEP** `*.stp; *.step`).

> **Note:** Items marked **Official CAD** are exact manufacturer or KiCad exports. Items marked **Reference Envelope STEP** are dimensionally accurate bounding-envelope solids generated for enclosure layout — **always verify exact mounting details with calipers on your physical parts before 3D printing final mounts.**

---

## Inventory & Sources

| File | Status | Key Dimensions (mm) | Notes / Source |
|---|---|---|---|
| `01_PCB_CircuitBlueprint.step` | **Official KiCad 10 Export** | `114.30 × 73.66 × 1.6` | Exported from `CircuitBlueprint/CircuitBlueprint.kicad_pcb`. Allow **25–30 mm** vertical clearance above PCB for ESP32, TO-220 MOSFET, & Dupont wires. (`F1`/`F2` radial polyfuse 3D shapes weren't in KiCad's stock library; pads are present at ~5.1 mm pitch.) |
| `02_PowerSupply_IRM-30-5ST/IRM-30ST.stp` | **Official Mean Well CAD** | `91.0 × 39.5 × 28.5` | Screw-terminal 30W 5V PSU (`IRM-30-5ST`). 4× Ø3.4 mm mounting holes at **80.0 mm** pitch. Leave 10–15 mm wire clearance at ends & add vent slots. |
| `02_PowerSupply_IRM-30-5ST/IRM-30.stp` | **Official Mean Well CAD** | `69.5 × 39.0 × 24.0` | Included from Mean Well's `IRM-30-3D.zip` (PCB-pin version, for reference). |
| `02_PowerSupply_IRM-30-5ST/IRM-30-SPEC.pdf` | **Official Datasheet** | — | Full mechanical drawings, pinout, and derating curves from Mean Well. |
| `03_Display_Adafruit_1.2in_7Seg/1271_1.2in_7_Segment_Backpack.step` | **Official Adafruit CAD** | `120.01 × 50.81` (PCB) | From `adafruit/Adafruit_CAD_Parts` (`1271`). Has **4× Ø2.00 mm corner mounting holes (M2 screws, `112.78 × 45.72 mm` spacing)**; also allow bezel pocket clearance (`~120.6 × 51.2 mm`) & rear depth for the `470 µF` decoupling cap soldered across `+` (`5V`) and `-` (`GND`). |
| `03_Display_Adafruit_1.2in_7Seg/1264_1.2in_7_Segment_Display.step` | **Official Adafruit CAD** | `~120.0 × 50.0 × 13.0` (combined height) | From `adafruit/Adafruit_CAD_Parts` (`1264`). Mate onto the `1271` backpack in SolidWorks. |
| `04_TRIAC_Dimmer_RobotDyn_4A_Envelope.step` | **Reference Envelope STEP** | `62.0 × 30.0 × 27.6` | RobotDyn 1CH 4A AC Dimmer (`DM-AC-1CH-4A`). No PCB mounting holes — print an insulated cradle + retainer clip. **Keep ≥ 5–6 mm mains isolation** from LV PCB and metal bells. |
| `05_TwinBell_4in_Clock_Envelope.step` | **Reference Envelope STEP** | `~112.0 × 52.0 × 155.0` | Harvested 4" twin-bell clock (`Ø102 mm` drum, two `Ø43 mm` top dome bells, central hammer post). **Caliper your harvested bell post spacing, thread (`M3`/`M4`), hammer swing clearance, and motor body.** |
| `06_WirelessCharger_Qi2_MagSafe/MagSafe_Qi2_16pc_MagnetRing_Ref.step` | **Reference Envelope STEP** | Ring `OD 54.1 × ID 46.0 × 2.0`; Key `5.0 × 10.0 × 2.0` | Standard MagSafe/Qi2 16-pc magnet ring + alignment bar magnet (`32.8 mm` center offset). Print pocket `~55.5–56.0 mm` ID; verify ring thickness with calipers. |
| `06_WirelessCharger_Qi2_MagSafe/Qi2_15W_Coil_and_PCB_Ref.step` | **Reference Envelope STEP** | Coil `OD 44.0 × ID 20.0 × 1.5`; Ferrite `OD 43.0 × 1.0`; Driver PCB `40.0 × 28.0 × 4.0` | Center coil inside the magnet ring. Driver PCB is offset along `-Y` so you can position it independently. **Keep plastic wall between coil/magnets and phone ≤ 1.0–1.5 mm thick with zero metal nearby.** |
| `07_Wago_221-413_Ref.step` | **Reference Envelope STEP** | `18.8 × 18.6 × 8.4` (levers closed); `~15.0 mm` H levers open | 3-conductor Wago 221-413 lever splice (`2×` needed for Live & Neutral mains splits, or `3×` if Earth is also split). 3× front wire-entry ports (`11 mm` strip length). |

---

## Key Enclosure Design Checkpoints
1. **Mains Safety Isolation:** Separate the **IRM-30-5ST** mains input, **Wago 221-413** splices, **DPST mains rocker**, and **RobotDyn TRIAC dimmer** in a dedicated mains bay with **≥ 5–6 mm** air/wall clearance from the ESP32 PCB and metal alarm bells, plus strain-relief on the UK mains cord.
2. **Wireless Charger Stack-Up:** Keep the top deck above the Qi2 coil and magnet ring **1.0–1.5 mm** thick (PLA/PETG), with **no metal screws or metal bell parts** within ~15–20 mm of the coil.
3. **Display Pocket, M2 Standoffs & Rear Access:** Extrude **4× M2 standoffs (`112.78 × 45.72 mm` spacing)** on the front panel (with thin foam/rubber washers for buzz damping), and allow rear depth & cable bend radius behind `1271` for both the `470 µF / 16V` electrolytic decoupling capacitor (soldered flat across `+` `5V` and `-` `GND`) and the 5-pin I2C cable going to `J9` on the main PCB.
4. **Controls & Cutouts:** Front/side cutouts for 2× KY-040 encoders (`J11`, `J12`), 3× MTS-101 toggle switches (`J14`–`J16`), 1× DPST mains rocker switch, and acoustic grill holes/slots for the 3W 8Ω speaker (`J7`).
5. **Wago 221-413 Mains Bay Pockets:** 3D-print two **`19.2 × 19.0 mm`** snap-in pockets separated by a **≥ 3–4 mm** plastic divider wall (Live vs. Neutral), leaving **~15 mm** overhead clearance so the orange levers can swing open and **15–20 mm** in front of the wire ports for mains cable bend radius.
