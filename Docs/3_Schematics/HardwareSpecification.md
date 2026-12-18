# Hardware Specification & Master Pinout Map
**Project:** ESP32 Dual-Core Sunrise Alarm Clock  
**Date:** December 2026  
**Document Status:** Final Fabricated PCB Revision (LM386 Audio + Verified Header Pinouts)  

---

## 1. PCB Specifications & Physical Metrics
* **Board Dimensions:** 114.30 mm × 73.66 mm (4.500" × 2.900") — 33 PCB footprints (`F1`/`F2` = 3A PPTC polyfuses; CAD exported to `SolidWorks Parts/01_PCB_CircuitBlueprint.step`).
* **Layer Stack:** 2-Layer FR-4 (1.6 mm thickness, 1 oz copper)
* **Routing Architecture:** Point-to-point manually hand-routed dual-layer board across Top Layer (`F.Cu`) and Bottom Layer (`B.Cu`).
* **Grounding Topology:** Discrete point-to-point manual ground return traces connecting each ground pad. **Zero filled copper zones / no solid copper pour**.
* **Vias:** **13 vias** (0.60 mm pad diameter, 0.30 mm drill hole) bridging signals and power between `F.Cu` and `B.Cu` layers:
  1. `+5V` Power Via at (113.665 mm, 87.63 mm)
  2. `GND` Return Via at (58.42 mm, 58.42 mm)
  3. `GPIO_21` (I2C SDA) Via at (96.52 mm, 50.80 mm)
  4. `GPIO_22` (I2C SCL) Via at (84.455 mm, 62.865 mm)
  5. `GPIO_22` (I2C SCL) Via at (86.36 mm, 48.26 mm)
  6. `GPIO_4` (Encoder 2 CLK) Via at (114.935 mm, 42.545 mm)
  7. `GPIO_18` (Audio DAC) Via at (79.375 mm, 42.545 mm)
  8. `GPIO_18` (Audio DAC) Via at (64.77 mm, 42.545 mm)
  9. `GPIO_23` (Encoder 2 SW) Via at (121.285 mm, 45.72 mm)
  10. `GPIO_23` (Encoder 2 SW) Via at (102.87 mm, 37.465 mm)
  11. `GPIO_32` (Encoder 1 DT) Via at (106.68 mm, 83.82 mm)
  12. `GPIO_27` (MOSFET Gate) Via at (78.74 mm, 53.34 mm)
  13. `GPIO_27` (MOSFET Gate) Via at (114.30 mm, 57.15 mm)
* **Track Widths:** Multi-tiered trace routing:
  * **1.20 mm Power & Ground Traces:** High-current paths for Twin-Bell Motor (`Net-(D1-K)`, `Net-(D1-A)`, `Q1` Source GND), Qi Wireless Charger (`Net-(J13-Pin_2)`, `J13` GND), and main `+5V` / `GND` distribution trunks.
  * **0.60 mm Audio & Decoupling Traces:** LM386 audio stage, bulk decoupling `C1`, and local filter links.
  * **0.20 mm Signal & Logic Traces:** All standard 3.3V/5V logic, I2C, switch sensing, and spare GPIO lines.
* **Power Supply:** Mean Well IRM-30-5ST (30W, 5V @ 6.0A continuous, screw-terminal model).

---

## 2. Master Pinout Table

| ESP32 GPIO | Direction | Function / Connected Subsystem | Power Rail | Electrical Protection & Circuit Details |
| :--- | :--- | :--- | :--- | :--- |
| **GPIO 21** | In/Out | I2C SDA (DS3231 RTC + HT16K33 Display) | 3.3V Logic | Shared hardware I2C bus (`0x68` RTC, `0x70` Display) |
| **GPIO 22** | Output | I2C SCL (DS3231 RTC + HT16K33 Display) | 3.3V Logic | Shared hardware I2C bus (`0x68` RTC, `0x70` Display) |
| **GPIO 36 (VP)**| Input (ISR)| RobotDyn AC Dimmer Zero-Cross (Z-C) | 3.3V Logic | Core 1 `LightController` (`Timer 1`), `7,500 µs` glitch blanking |
| **GPIO 26** | Output | RobotDyn AC Dimmer Gate Pulse | 3.3V Logic | Core 1 `LightController` (`Timer 1`), fires `40 µs` MOC3021 pulse |
| **GPIO 34** | Input | Toggle Switch 1 (Light Sequence Arm/Disarm)| 3.3V Logic | Input-only pin. 10kΩ external pull-down to GND (`R4`) |
| **GPIO 35** | Input | Toggle Switch 2 (Audio Chimes Arm/Disarm) | 3.3V Logic | Input-only pin. 10kΩ external pull-down to GND (`R5`) |
| **GPIO 39 (VN)**| Input | Toggle Switch 3 (Bell Arm/Disarm) | 3.3V Logic | Input-only pin. 10kΩ external pull-down to GND (`R6`) |
| **GPIO 25** | Input (ISR)| Rotary Encoder 1 CLK (Lamp / Time Adjust) | 3.3V Logic | Full Gray-code quadrature decoding (`INPUT_PULLUP`) |
| **GPIO 32** | Input (ISR)| Rotary Encoder 1 DT (Lamp / Time Adjust) | 3.3V Logic | Full Gray-code quadrature decoding (`INPUT_PULLUP`) |
| **GPIO 33** | Input | Rotary Encoder 1 SW (Pushbutton) | 3.3V Logic | Internal `INPUT_PULLUP` enabled in firmware |
| **GPIO 4** | Input (ISR)| Rotary Encoder 2 CLK (Display / Menu) | 3.3V Logic | Full Gray-code quadrature decoding (`INPUT_PULLUP`) |
| **GPIO 13** | Input (ISR)| Rotary Encoder 2 DT (Display / Menu) | 3.3V Logic | Full Gray-code quadrature decoding (`INPUT_PULLUP`) |
| **GPIO 23** | Input | Rotary Encoder 2 SW (Pushbutton) | 3.3V Logic | Internal `INPUT_PULLUP` enabled in firmware (short-click / 1.5s hold) |
| **GPIO 18** | Output (PWM)| Direct Audio DAC (70s Flash Birdsong) | 3.3V → 5V Amp | `10-bit 78.125 kHz` LEDC PWM (Ch 7 / Timer 3, `20 kHz` 2× interp) → `R1 (10kΩ)` / `R7 (1kΩ)` / `C3 (47nF installed, ~3.7 kHz LPF)` / `C4 (10µF)` → LM386 Pin 3 (`IN+`) |
| **GPIO 27** | Output (PWM)| Twin-Bell Motor Driver (MOSFET Gate) | 5V Motor | IRLZ44N Gate: 330Ω series (`R3`) + 10kΩ pull-down (`R2`); `80 ms @ 80%` kickstart + `25–30%` running PWM (`2s ON / 1s OFF`) |
| **GPIO 16** | Spare | Freed (formerly DFPlayer Mini TX/RX2) | N/A | Available for future expansion |
| **GPIO 17** | Spare | Freed (formerly DFPlayer Mini RX/TX2) | N/A | Available for future expansion |
| **GPIO 19** | Spare | Reserved for Future Expansion | N/A | Available for future expansion |

---

## 3. Complete 33-Component Bill of Materials (BOM)

| Ref | Value | Function | Exact Footprint | Connector / Package Type |
| :--- | :--- | :--- | :--- | :--- |
| **J1** | `5V Power In` | Main DC Input from PSU | `TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-2_1x02_P5.00mm_Horizontal` | 2-pin 5.00mm Screw Terminal |
| **J2** | `J_ESP_Left` | ESP32 DevKitC Left Pins 1–19 | `Connector_PinSocket_2.54mm:PinSocket_1x19_P2.54mm_Vertical` | 19-pin 2.54mm Female Socket (Antenna left) |
| **J3** | `J_ESP_Right` | ESP32 DevKitC Right Pins 20–38 | `Connector_PinSocket_2.54mm:PinSocket_1x19_P2.54mm_Vertical` | 19-pin 2.54mm Female Socket (25.40mm row spacing, rotated -90°) |
| **J4** | `DS3231_Mini` | RTC Module Interface | `Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Vertical` | 5-pin 2.54mm Male Pin Header |
| **J5** | `J_LM386_Left` | LM386 DIP-8 Pins 1–4 (`GAIN, IN-, IN+, GND`) | `Connector_PinSocket_2.54mm:PinSocket_1x04_P2.54mm_Vertical` | 4-pin 2.54mm Female Socket (or half of 8-pin DIP socket, notch UP) |
| **J6** | `J_LM386_Right` | LM386 DIP-8 Pins 5–8 (`VOUT, +5V, BYPASS, GAIN`) | `Connector_PinSocket_2.54mm:PinSocket_1x04_P2.54mm_Vertical` | 4-pin 2.54mm Female Socket (7.62mm DIP-8 spacing, rotated 180°, notch UP) |
| **J7** | `J_SPEAKER` | 3W 8Ω Speaker Audio Output | `Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical` | 2-pin 2.54mm Male Pin Header |
| **J8** | `J_OUT_TO_TRIAC_DIMMER`| Dimmer Cable Interface | `Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical` | 4-pin 2.54mm Male Pin Header |
| **J9** | `J_Display` | 7-Segment Cable Interface | `Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Vertical` | 5-pin 2.54mm Male Pin Header |
| **J10** | `J_OutToMotor`| Motor Output Terminal | `TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-2_1x02_P5.00mm_Horizontal` | 2-pin 5.00mm Screw Terminal |
| **J11** | `J_ToRotaryEncoder1` | Rotary Enc 1 (Lamp / Time) Cable | `Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Vertical` | 5-pin 2.54mm Male Pin Header |
| **J12** | `J_ToRotaryEncoder2` | Rotary Enc 2 (Display / Menu) Cable | `Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Vertical` | 5-pin 2.54mm Male Pin Header |
| **J13** | `J_ToWirelessCharger` | Qi Charger Dock Output | `TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-2_1x02_P5.00mm_Horizontal` | 2-pin 5.00mm Screw Terminal |
| **J14** | `J_ToSwitch1`| Switch 1 (Light Arm) Cable| `Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical` | 2-pin 2.54mm Male Pin Header |
| **J15** | `J_ToSwitch2`| Switch 2 (Audio Arm) Cable| `Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical` | 2-pin 2.54mm Male Pin Header |
| **J16** | `J_ToSwitch3`| Switch 3 (Bell Arm) Cable | `Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical` | 2-pin 2.54mm Male Pin Header |
| **Q1** | `IRLZ44N` | Bell Motor Logic-Level MOSFET | `Package_TO_SOT_THT:TO-220-3_Vertical` | TO-220 N-Channel Power MOSFET |
| **D1** | `1N5819` | Motor Schottky Flyback Diode| `Diode_THT:D_DO-41_SOD81_P7.62mm_Horizontal` | DO-41 Axial Schottky Diode |
| **F1** | `3A 72V PPTC` | Motor Short/Overcurrent Polyfuse| `Fuse:Fuse_Bourns_MF-RG500` | 3A Radial Resettable Polyfuse (5.1mm pitch) |
| **F2** | `3A 72V PPTC`| Qi Charger Overcurrent Polyfuse| `Fuse:Fuse_Bourns_MF-RG500` | 3A Radial Resettable Polyfuse (5.1mm pitch) |
| **C1** | `470 uF` | Audio 5V Bulk Decoupling Cap| `Capacitor_THT:CP_Radial_D8.0mm_P3.80mm` | 470µF 16V+ Radial Electrolytic Can |
| **C2** | `100nF` | Qi Charger Switching Filter | `Capacitor_THT:C_Disc_D4.7mm_W2.5mm_P5.00mm` | 100nF Ceramic Disc Capacitor |
| **C3** | `10nF` *(47nF installed)* | GPIO 18 Audio Low-Pass Filter Cap | `Capacitor_THT:C_Disc_D4.7mm_W2.5mm_P5.00mm` | 47nF Ceramic/Film Cap (~3.7 kHz LPF with R1/R7) |
| **C4** | `10uF` | Audio Input AC Coupling Cap | `Capacitor_THT:CP_Radial_D5.0mm_P2.00mm` | 10µF Radial Electrolytic (`+` toward filter, `-` to LM386 IN+) |
| **C5** | `10uF` | LM386 Pin 7 BYPASS Ripple Cap | `Capacitor_THT:CP_Radial_D5.0mm_P2.00mm` | 10µF Radial Electrolytic (`+` to Pin 7, `-` to GND) |
| **C6** | `220uF` | LM386 Pin 5 VOUT Speaker Coupling | `Capacitor_THT:CP_Radial_D8.0mm_P3.80mm` | 220µF Radial Electrolytic (`+` to Pin 5, `-` to `SPK_POS`) |
| **R1** | `10Kohm` | Audio DAC Divider / Filter Series | `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |
| **R2** | `10Kohm` | MOSFET Gate Pull-Down Resistor| `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |
| **R3** | `330ohm` | MOSFET Gate Series Resistor | `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |
| **R4** | `10Kohm` | Switch 1 Pull-Down Resistor | `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |
| **R5** | `10Kohm` | Switch 2 Pull-Down Resistor | `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |
| **R6** | `10Kohm` | Switch 3 Pull-Down Resistor | `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |
| **R7** | `1Kohm` | Audio DAC Divider Shunt (to GND) | `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |

> [!NOTE]
> **Display Backpack Decoupling Modification:** A **470 µF / 16V** electrolytic capacitor was soldered directly across the `+` (`5V`) and `-` (`GND`) header pins on the back of the Adafruit 1.2" 7-Segment Display backpack to absorb HT16K33 LED multiplexing spikes locally and eliminate acoustic/speaker buzz.
