# Sunrise Alarm Clock - Software Architecture & Hardware Specification

## 1. Architectural Overview
The Sunrise Alarm Clock firmware follows an event-driven, non-blocking modular architecture designed specifically for the dual-core ESP32. 

Low-level hardware concerns are encapsulated into six dedicated subsystem managers. A central coordinator arbitrates the high-level system states, while time-critical AC zero-crossing operations are decoupled from standard I/O to guarantee zero light flicker.

---

## 2. Top-Level Class Diagram

```mermaid
classDiagram
    direction TB

    class SystemState {
        <<enumeration>>
        IDLE
        SUNRISE_ACTIVE
        ALARM_SOUNDING
        MANUAL_OVERRIDE
        SETTINGS_MENU
    }

    class ClockController {
        -SystemState currentState
        -TimeManager timeMgr
        -LightController lightCtrl
        -DisplayManager displayMgr
        -InputManager inputMgr
        -AlarmManager alarmMgr
        +init() void
        +update() void
        +getState() SystemState
        +setState(SystemState newState) void
    }

    class TimeManager {
        +init() bool
        +update() void
        +getCurrentTime() DateTime
        +getAlarmTime() DateTime
        +setAlarmTime(DateTime newAlarm) void
    }

    class LightController {
        -uint8_t currentBrightness
        +init(uint8_t zcPin, uint8_t gatePin) void
        +setBrightness(uint8_t percent) void
        +getBrightness() uint8_t
        +startSunriseRamp(uint16_t durationMinutes) void
        +onZeroCrossISR() void
        +onTimerFireISR() void
    }

    class DisplayManager {
        -uint8_t i2cAddress
        +init(uint8_t address = 0x70) bool
        +showTime(uint8_t hour, uint8_t min, bool colon) void
        +showBrightness(uint8_t percent) void
        +showStatus(const char* text) void
        +setBrightness(uint8_t level) void
    }

    class InputManager {
        +init() void
        +update() void
        +isLightArmed() bool
        +isAudioArmed() bool
        +isBellArmed() bool
        +getTimeEncoderDelta() int
        +getMenuEncoderDelta() int
        +isTimeButtonPressed() bool
        +isMenuButtonPressed() bool
    }

    class AlarmManager {
        -bool lightAlarmActive
        -bool audioAlarmActive
        -bool bellAlarmActive
        +init() void
        +update(DateTime now) void
        +triggerSunrise() void
        +triggerAudio() void
        +triggerBell() void
        +silenceBell() void
        +silenceAudio() void
        +dismissAll() void
    }

    ClockController --> SystemState : tracks
    ClockController *-- TimeManager : manages
    ClockController *-- LightController : manages
    ClockController *-- DisplayManager : manages
    ClockController *-- InputManager : manages
    ClockController *-- AlarmManager : manages
```

---

## 3. Subsystem Breakdown & Physical UX Flow

| Subsystem | Managed Hardware | Physical UX & Operational Logic |
| :--- | :--- | :--- |
| **`ClockController`** | ESP32 Core | Orchestrates the system state machine (`IDLE`, `SUNRISE_ACTIVE`, `ALARM_SOUNDING`, `MANUAL_OVERRIDE`, `SETTINGS_MENU`). Polls all subsystems non-blockingly. |
| **`TimeManager`** | DS3231 RTC Module (I2C: `0x68`) | Battery-backed high-precision timekeeping independent of mains/Wi-Fi (FR-05). Calculates dynamic sunrise start time ($T_{\text{alarm}} - \text{SUNRISE\_DURATION\_MINS}$ [currently set to 30m]). |
| **`LightController`** | RobotDyn TRIAC Dimmer + Philips DimTone LED | Core 1 UK 50 Hz zero-crossing phase-angle dimming (`GPIO 36` Z-C + `GPIO 26` Gate + dedicated `Timer 1`, `7,500 µs` glitch blanking, `8,300–600 µs` window, `40 µs` gate pulse). Executes `SUNRISE_DURATION_MINS` (30m) curve with manual **override protection** (`max(current, calculated)`). |
| **`DisplayManager`** | **Adafruit 1.2" 4-Digit 7-Segment (HT16K33 I2C: `0x70`)** | High-visibility 1.2" (30.5mm) red digits with NVS-persisted brightness (`0–15`) & `12H`/`24H` mode, top-left PM dot, field blinking during edits, and a `470 µF` backpack cap eliminating multiplex buzz. |
| **`InputManager`** | 2× Encoders + 3× Toggle Switches | **Gray-Code Quadrature + Independent Arming:**<br>• **ISRs:** Dual-pin (`CLK`+`DT`) `INPUT_PULLUP` with DRAM `QEM_TABLE` & `portMUX_TYPE` spinlock.<br>• **Switch 1 / 2 / 3:** Arm/Disarm Light / Audio / Bell.<br>• **Knob 1:** Manual lamp dimming (5% per click) + click lamp toggle.<br>• **Knob 2:** Display brightness (`d 0–15`), short-click Set Alarm, 1.5s hold Set Clock + `12H`/`24H`. |
| **`AlarmManager`** | Direct Flash Birdsong DAC (LM386N) + Twin-Bell Motor (MOSFET) | **Native 70s Birdsong + Tactile Safety Logic:**<br>• **Direct Audio (`GPIO 18`):** `10-bit 78.125 kHz` LEDC PWM (Ch 7 / Timer 3, `20 kHz` 2× interp, anti-pop DC bias ramp) playing a `70.0 s` seamless 2 s equal-power crossfade blackbird loop (`BirdAudioData.h`) into an LM386N DIP-8 + `3W 8Ω` speaker.<br>• **Audio Switch 2 Resume/Dismiss:** Flipping Switch 2 OFF during the 5m pre-alarm build-up stops audio but allows resuming if flipped back ON; flipping OFF at/after $T_{\text{alarm}}$ latches `audioDismissed` OFF.<br>• **Bell Kickstart & Toggle (`bellDismissed`):** `80 ms @ 80%` kickstart + `30%` running PWM (`2s ON / 1s OFF`); Switch 3 same-minute dismissal.<br>• **Auto-Shutoff:** `AUTO_SHUTOFF_MILLIS` (5 minutes) unattended safety timeout for bell and audio. |

---

### 3.1 Configurable Wake-Up Timeline & Mathematical Curves

The wake-up sequence is governed by a dynamic, non-blocking timeline engine parameterized by user-editable compile-time constants in `AlarmManager.h`:

| Parameter Constant | Role | Current Default Setting | Physical / Safety Constraint |
| :--- | :--- | :--- | :--- |
| `SUNRISE_DURATION_MINS` | Sunrise light ramp duration before alarm | `30` (minutes) | Physical lamp maximum: 100% |
| `SUNRISE_MAX_BRIGHTNESS` | Target peak light brightness | `100` (%) | Clamped between `SUNRISE_MIN_BRIGHTNESS` (1%) and 100% |
| `AUDIO_RAMP_MINS` | Nature/bird audio fade-in duration before alarm | `5` (minutes) | Direct 10-bit PWM Flash DAC volume scale: 0–30 |
| `AUDIO_MAX_VOLUME` | Target wake-up audio volume | `15` (level 0–30) | Keep $\le 18$ on 5V USB to prevent rail brownouts |
| `BELL_PWM_DUTY_PERCENT` | Clapper motor PWM duty cycle | `30` (%) | `80 ms @ 80%` kickstart + ~25–30% run (~1.5V eff. on 5–6V) |
| `AUTO_SHUTOFF_MILLIS` | Unattended alarm safety timeout | `300000` (5 minutes) | Prevents motor burnout and battery/power waste |

#### Dynamic Timeline Phases:
1. **Phase 1: Sunrise Light Ramp ($T_{\text{alarm}} - \text{SUNRISE\_DURATION\_MINS}$ [currently 30m] $\to T_{\text{alarm}}$):**
   * Computes elapsed minutes $t \in [0, \text{SUNRISE\_DURATION\_MINS}]$.
   * Evaluates user-customizable single mathematical curve:
     $$\text{raw} = 0.5 \cdot e^{0.176 \cdot t}$$
   * Output is automatically clamped to $[\text{SUNRISE\_MIN\_BRIGHTNESS}, \text{SUNRISE\_MAX\_BRIGHTNESS}]$.
   * **Manual Brightness Protection:** If user manually dialed lamp higher via Knob 1, the curve will **never decrease** brightness ($\text{brightness} = \max(\text{current}, \text{calculated})$).
   * **Alarm Hold:** Once $T_{\text{alarm}}$ is reached, the math curve ceases execution and the light freezes at its reached peak. Flipping Switch 1 down disarms future alarms without extinguishing the active room lamp.

2. **Phase 2: Nature/Bird Audio Fade-In ($T_{\text{alarm}} - \text{AUDIO\_RAMP\_MINS}$ [currently 5m] $\to T_{\text{alarm}}$):**
   * Computes elapsed minutes $t \in [0, \text{AUDIO\_RAMP\_MINS}]$.
   * Evaluates user-customizable single mathematical curve:
     $$\text{raw} = 2.0 + 2.6 \cdot t$$
   * Output is automatically clamped to $[\text{AUDIO\_MIN\_VOLUME}, \text{AUDIO\_MAX\_VOLUME}]$.
   * If Switch 2 is flicked down **during the 5-minute pre-alarm build-up** (`isAtAlarmTime == false`), audio stops immediately and will **resume** at the current ramp volume if flipped back up. Once at or after $T_{\text{alarm}}$, flicking Switch 2 down latches `audioDismissed` so it stays silent even if flipped back up.

3. **Phase 3: Alarm Time Reached ($T_{\text{alarm}}$):**
   * Mechanical twin-bell clapper motor begins cadence pulsing (`80 ms @ 80%` breakaway kickstart followed by `25–30%` running PWM: 2s ringing / 1s pause).
   * **Same-Minute Deactivation Toggle (`bellDismissed`):** Flipping Switch 3 down silences the bell immediately. Flipping it back UP within the same minute arms it for the next alarm cycle without re-triggering. The toggle automatically clears once the alarm minute rolls over so same-day alarms (e.g. afternoon naps) fire normally.
   * **Auto-Shutoff:** If unattended for `AUTO_SHUTOFF_MILLIS` (currently 5 minutes), bell and audio shut off automatically while remaining armed for subsequent alarms.

---

---

## 4. Dual-Core Execution & Anti-Flicker Model

To satisfy **NFR-01 (Zero Acoustic Buzzing & Zero Flicker)**, phase-angle timing is protected from microsecond timing jitter:

```mermaid
flowchart TD
    subgraph ESP32["ESP32 Dual-Core Architecture"]
        subgraph Core0["Core 0 (Background / Async Tasks)"]
            Net["Network / Wi-Fi Stack (FreeRTOS)"]
            Web["Web Configuration Server (Optional)"]
            NTP["NTP Time Sync Client"]
        end

        subgraph Core1["Core 1 (Application & Real-Time Hardware Engine)"]
            ISR_ZC["Zero-Cross Hardware ISR (GPIO 36)"]
            TimerISR["Hardware Timer 1 ISR (GPIO 26 TRIAC Gate)"]
            AudioISR["Hardware Timer 0 ISR (GPIO 18 20kHz Bird DAC)"]
            
            subgraph Loop["Main Arduino loop()"]
                IM["InputManager (Gray-Code Encoders + Switches)"]
                TM["TimeManager::update()"]
                AM["AlarmManager::update()"]
                DM["DisplayManager (HT16K33 I2C)"]
                LC["LightController::setBrightness()"]
            end
        end
    end

    ISR_ZC -->|Starts 64-bit Timer 1 Delay| TimerISR
    TimerISR -->|Fires Gate Pulse (40us)| TRIAC["RobotDyn Dimmer"]
    Loop -.->|Sets Phase Angle Delay| TimerISR
    Loop -.->|Controls Birdsong & Bell| AudioISR
```

---

## 5. Master Hardware Pinout & Electrical Rails

> [!IMPORTANT]
> **Power Rail Distribution:** 
> * **3.3V Rail:** Low-power logic only (Switches, Encoder pull-ups, Dimmer logic, RTC).
> * **5V Rail (Mean Well 30W):** High-power actuators, audio, and display (LM386N Audio Amp, Twin-Bell Motor, Adafruit 1.2" Display, Qi Wireless Charger). This places **0mA load** on the ESP32 3.3V regulator for the display and external modules!
> * **I2C Bus Sharing:** Both the DS3231 RTC (`0x68`) and the Adafruit 1.2" Display (`0x70`) share the hardware I2C bus on `GPIO 21` (SDA) and `GPIO 22` (SCL). `GPIO 16`, `GPIO 17`, and `GPIO 19` are free spare expansion pins.

| Component | Pin Function | ESP32 GPIO | Direction | Power Rail | Electrical Wiring & Protection Notes |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **DS3231 RTC** | SDA | `GPIO 21` | In/Out | **3.3V** | Shared I2C Bus (`0x68`). |
| **DS3231 RTC** | SCL | `GPIO 22` | Output | **3.3V** | Shared I2C Bus (`0x68`). |
| **Adafruit 1.2" Display**| SDA | `GPIO 21` | In/Out | **5V (Power)** | Shared I2C Bus (`0x70`). Powered from 5V rail (`470 µF` cap across `+`/`-`); 3.3V I/O compatible. |
| **Adafruit 1.2" Display**| SCL | `GPIO 22` | Input | **5V (Power)** | Shared I2C Bus (`0x70`). Powered from 5V rail; 3.3V I/O compatible. |
| **RobotDyn Dimmer** | Zero-Cross (Z-C) | `GPIO 36` (VP) | Input (ISR) | **3.3V (Logic)**| Core 1 `LightController` (`Timer 1`), `7,500 µs` blanking. Onboard pull-up to 3.3V. |
| **RobotDyn Dimmer** | Gate / PWM | `GPIO 26` | Output | 3.3V Logic | Core 1 `LightController` (`Timer 1`), drives MOC3021 optoisolator (`40 µs` pulse). |
| **Toggle Switch 1** | Light Arm/Disarm | `GPIO 34` | Input | **3.3V High-Side** | Input-only. External 10kΩ pull-down to GND (`R4`). |
| **Toggle Switch 2** | Audio Arm/Disarm | `GPIO 35` | Input | **3.3V High-Side** | Input-only. External 10kΩ pull-down to GND (`R5`). |
| **Toggle Switch 3** | Bell Arm/Disarm | `GPIO 39` (VN) | Input | **3.3V High-Side** | Input-only. External 10kΩ pull-down to GND (`R6`). |
| **Rotary Enc 1 (Lamp)**| CLK | `GPIO 25` | Input (ISR) | **3.3V (VCC)** | Full Gray-code quadrature decoding (`INPUT_PULLUP`). |
| **Rotary Enc 1 (Lamp)**| DT | `GPIO 32` | Input (ISR) | **3.3V (VCC)** | Full Gray-code quadrature decoding (`INPUT_PULLUP`). |
| **Rotary Enc 1 (Lamp)**| SW (Button) | `GPIO 33` | Input | 3.3V Logic | Internal `INPUT_PULLUP` enabled in firmware. |
| **Rotary Enc 2 (Menu)**| CLK | `GPIO 4` | Input (ISR) | **3.3V (VCC)** | Full Gray-code quadrature decoding (`INPUT_PULLUP`). |
| **Rotary Enc 2 (Menu)**| DT | `GPIO 13` | Input (ISR) | **3.3V (VCC)** | Full Gray-code quadrature decoding (`INPUT_PULLUP`). |
| **Rotary Enc 2 (Menu)**| SW (Button) | `GPIO 23` | Input | 3.3V Logic | Internal `INPUT_PULLUP` enabled in firmware. |
| **LM386 Audio Stage** | DAC Output | `GPIO 18` | Output (PWM) | **3.3V → 5V Amp** | `10-bit 78.125 kHz` LEDC PWM (Ch 7 / Timer 3) → `R1 (10kΩ)`/`R7 (1kΩ)`/`C3 (47nF)`/`C4 (10µF)` → LM386 IN+. |
| **Twin-Bell Motor** | MOSFET Gate | `GPIO 27` | Output (PWM) | **5V (Motor Rail)**| IRLZ44N gate: `330Ω` series (`R3`) + `10kΩ` pull-down (`R2`); `80 ms @ 80%` kickstart + `30%` run. |
| *Spare / Expansion* | Freed UART | `GPIO 16, 17` | Spare | N/A | Formerly DFPlayer TX/RX2 (now free). |
| *Spare / Expansion* | Reserved | `GPIO 19` | Spare | N/A | Free spare GPIO pin. |

---

## 6. Critical Hardware Safety & Circuit Specifications

### 1. I2C Bus Architecture:
* The **Adafruit 1.2" 4-Digit 7-Segment Display** (HT16K33 driver, default address **`0x70`**) and the **DS3231 RTC** (address **`0x68`**) share the hardware I2C bus (`GPIO 21` SDA, `GPIO 22` SCL).
* **Power Isolation:** The Adafruit display is powered from the **5V power bus** (drawing up to 150mA from the 30W Mean Well SMPS), completely eliminating current/thermal stress on the ESP32’s 3.3V LDO regulator.
* **Spare GPIOs:** `GPIO 16`, `GPIO 17`, and `GPIO 19` are completely free for future expansion (with `GPIO 18` driving the direct Flash birdsong PWM DAC).

### 2. ZS-042 Battery Charging Disconnect:
* The 200Ω SMD resistor labeled **`201`** (or adjacent diode) on the ZS-042 board must be **desoldered / snipped** to safely use standard **CR2032** primary batteries.
* If using the Raspberry Pi Mini DS3231 board with 5-pin female socket, a CR1220/CR927 coin cell or external 3V battery leads are soldered to the board's battery pads.

### 3. Bell Motor Protection & Ringing Cadence:
* **PWM Chopping + Kickstart:** ESP32 `GPIO 27` opens every 2s ringing burst with an **80 ms, 80% PWM kickstart pulse** to reliably overcome clapper static friction before stepping down to **25–30% running PWM** (~1.5V effective) to protect the 1.5V DC motor.
* **Thermal Protection:** Fast **1N5819 Schottky flyback diode** across motor terminals + **3A 72V PPTC resettable polyfuse** (`F1`) in series with the motor coil.
* **Firmware Cadence:** **2 seconds ringing $\rightarrow$ 1 second pause $\rightarrow$ repeat up to `AUTO_SHUTOFF_MILLIS` (currently 5 minutes maximum timeout)**.

### 4. Qi Wireless Phone Charger Protection & Star Topology:
* **Star-Power Isolation:** The wireless charger connector (`J13`) is situated immediately adjacent to `J1` (5V Main Power In). Heavy inductive current ($1.0\text{ A} - 1.5\text{ A}$) loops strictly in the bottom-right corner without traversing the motherboard or entering sensitive audio/MCU grounds.
* **Overcurrent Protection:** In-line **3A 72V PPTC Resettable Polyfuse** (`F2`) prevents phone dock coil faults from browning out the alarm clock.
* **Transient Decoupling:** Filter capacitor (`C2`) absorbs $110\text{ kHz} - 205\text{ kHz}$ primary coil switching hash.

### 5. Audio & Display Decoupling:
* **LM386N Filtering & Rail Decoupling:** `R1` (`10kΩ`) + `R7` (`1kΩ`) + `C3` (`47nF` installed, ~3.7 kHz LPF) attenuate the `78.125 kHz` PWM carrier into `C4` (`10µF`) AC coupling, while **`C1` (`470 µF / 16V`)** and **`C5` (`10 µF` on Pin 7 BYPASS)** stabilize the 5V amp supply and `C6` (`220 µF`) DC-blocks the speaker.
* **Display Backpack Decoupling:** A **470 µF / 16V electrolytic capacitor** soldered directly across `+` (`5V`) and `-` (`GND`) on the Adafruit 1.2" display backpack eliminates HT16K33 LED-multiplex rail ripple and speaker buzz.

---

## 7. Power Budget & Sizing Analysis

The system is powered by the **Mean Well IRM-30-5ST (30W, 5V @ 6.0A continuous)** enclosed switching power supply with screw terminals:

| Subsystem / Load | Typical Current | Peak Current | Sourced Rail |
| :--- | :--- | :--- | :--- |
| **ESP32 DevKit** (CPU + Wi-Fi TX burst) | 120 mA | 500 mA | 5V Rail (Internal 3.3V LDO) |
| **LM386N Audio Amp + 3W 8Ω Speaker** | 120 mA | 800 mA | 5V Rail (Decoupled by `C1`, `C5`) |
| **1.5V Bell Clapper Motor** (PWM Chopped) | 350 mA | 1,200 mA | 5V Rail (Protected by `F1` & `D1`) |
| **Adafruit 1.2" HT16K33 7-Segment** | 40 mA | 150 mA | 5V Rail |
| **Qi Wireless Phone Charger Dock** | 0 mA (Idle) | 1,200 mA | 5V Rail (Protected by `F2` & `C2`) |
| **Low-Power Logic** (RTC, Dimmer Optos, Encoders) | 20 mA | 50 mA | 3.3V Rail (from ESP32 LDO) |
| **TOTAL WORST-CASE SIMULTANEOUS LOAD** | **~680 mA** | **~4,100 mA (4.1A)** | **5V Bus** |

> [!NOTE]
> **Power Margin:** Under total simultaneous worst-case operation (Wi-Fi syncing + audio chime blasting + bell clapper ringing + phone fast-charging on dock), the total current draw is $\approx 4.1\text{ A}$, which is **68% of the power supply's 6.0A continuous capacity**. This guarantees a **>30% safety margin** and eliminates any risk of brownout resets.

---

## 8. Motherboard Physical Specifications & Master BOM

### PCB Mechanical Specifications:
* **Dimensions:** $114.30\text{ mm} \times 73.66\text{ mm}$ ($4.500" \times 2.900"$) — 33 PCB footprints (STEP exported in `SolidWorks Parts/01_PCB_CircuitBlueprint.step`).
* **Layer Stack:** 2-Layer FR4 ($1.6\text{ mm}$ thickness, 1 oz copper).
* **Routing Architecture:** Point-to-point manually hand-routed dual-layer board across Top Layer (`F.Cu`) and Bottom Layer (`B.Cu`).
* **Grounding Topology:** Discrete point-to-point manual ground return traces connecting each ground pad. **Zero filled copper zones / no solid copper pour**.
* **Vias:** **13 vias** (0.60 mm pad diameter, 0.30 mm drill hole) bridging tracks between `F.Cu` and `B.Cu` (`+5V`, `GND`, `GPIO_21`, `GPIO_22` ×2, `GPIO_4`, `GPIO_18` ×2, `GPIO_23` ×2, `GPIO_32`, `GPIO_27` ×2).
* **Track Widths:** Multi-tiered trace routing:
  * **1.20 mm Power & Ground Traces:** High-current paths for Twin-Bell Motor (`Net-(D1-K)`, `Net-(D1-A)`, `Q1` Source GND), Qi Wireless Charger (`Net-(J13-Pin_2)`, `J13` GND), and main `+5V` / `GND` distribution trunks.
  * **0.60 mm Audio & Decoupling Return:** LM386 audio stage, `C1` bulk decoupling return, and local filter traces.
  * **0.20 mm Signal & Logic Traces:** All standard 3.3V/5V logic, I2C, switch sensing, and spare GPIO lines.

---

### Master Bill of Materials (BOM) & Footprint Manifest (33 Components):

| Ref | Value / Label | Functional Role | Exact KiCad Footprint | Physical Part / Connector Type |
| :--- | :--- | :--- | :--- | :--- |
| **J1** | `5V Power In` | Main DC Input from Mean Well PSU | `TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-2_1x02_P5.00mm_Horizontal` | 2-pin 5.00mm Screw Terminal |
| **J2** | `J_ESP_Left` | ESP32 DevKitC (Pins 1–19) | `Connector_PinSocket_2.54mm:PinSocket_1x19_P2.54mm_Vertical` | 19-pin 2.54mm Female Socket |
| **J3** | `J_ESP_Right` | ESP32 DevKitC (Pins 20–38) | `Connector_PinSocket_2.54mm:PinSocket_1x19_P2.54mm_Vertical` | 19-pin 2.54mm Female Socket ($25.40\text{mm}$ spacing, -90°) |
| **J4** | `DS3231_Mini` | Real-Time Clock Module | `Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Vertical` | 5-pin 2.54mm Male Pin Header |
| **J5** | `J_LM386_Left` | LM386 DIP-8 (Pins 1–4) | `Connector_PinSocket_2.54mm:PinSocket_1x04_P2.54mm_Vertical` | 4-pin 2.54mm Female Socket (or 8-pin DIP socket) |
| **J6** | `J_LM386_Right` | LM386 DIP-8 (Pins 5–8) | `Connector_PinSocket_2.54mm:PinSocket_1x04_P2.54mm_Vertical` | 4-pin 2.54mm Female Socket ($7.62\text{mm}$ spacing, 180°) |
| **J7** | `J_SPEAKER` | 3W 8Ω Speaker Audio Output | `Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical` | 2-pin 2.54mm Male Pin Header |
| **J8** | `J_OUT_TO_TRIAC_DIMMER` | AC Dimmer Module Connection | `Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical` | 4-pin 2.54mm Male Pin Header |
| **J9** | `J_Display` | HT16K33 7-Segment Display | `Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Vertical` | 5-pin 2.54mm Male Pin Header |
| **J10** | `J_OutToMotor` | 1.5V Bell Clapper Motor Output | `TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-2_1x02_P5.00mm_Horizontal` | 2-pin 5.00mm Screw Terminal |
| **J11** | `J_ToRotaryEncoder1` | Rotary Encoder 1 (Lamp / Time) | `Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Vertical` | 5-pin 2.54mm Male Pin Header |
| **J12** | `J_ToRotaryEncoder2` | Rotary Encoder 2 (Display / Menu) | `Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Vertical` | 5-pin 2.54mm Male Pin Header |
| **J13** | `J_ToWirelessCharger`| Qi Wireless Charging Dock Output | `TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-2_1x02_P5.00mm_Horizontal` | 2-pin 5.00mm Screw Terminal |
| **J14** | `J_ToSwitch1` | Toggle Switch 1 (Light Arm) | `Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical` | 2-pin 2.54mm Male Pin Header |
| **J15** | `J_ToSwitch2` | Toggle Switch 2 (Audio Arm) | `Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical` | 2-pin 2.54mm Male Pin Header |
| **J16** | `J_ToSwitch3` | Toggle Switch 3 (Bell Arm) | `Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical` | 2-pin 2.54mm Male Pin Header |
| **Q1** | `IRLZ44N` | Logic-Level N-MOSFET (Motor Driver) | `Package_TO_SOT_THT:TO-220-3_Vertical` | TO-220 Through-Hole |
| **D1** | `1N5819` | Schottky Flyback Diode (across motor) | `Diode_THT:D_DO-41_SOD81_P7.62mm_Horizontal` | DO-41 Axial Diode (7.62mm pitch) |
| **F1** | `3A 72V PPTC` | Motor Short & Runaway Polyfuse | `Fuse:Fuse_Bourns_MF-RG500` | 3A Radial PTC Disc (5.1mm pitch) |
| **F2** | `3A 72V PPTC` | Wireless Charger Overcurrent Polyfuse | `Fuse:Fuse_Bourns_MF-RG500` | 3A Radial PTC Disc (5.1mm pitch) |
| **C1** | `470 uF` | Audio 5V Bulk Decoupling Capacitor | `Capacitor_THT:CP_Radial_D8.0mm_P3.80mm` | Radial Electrolytic Can (8mm dia) |
| **C2** | `100nF` | Wireless Charger Switching Filter | `Capacitor_THT:C_Disc_D4.7mm_W2.5mm_P5.00mm` | 100nF Ceramic Disc Capacitor |
| **C3** | `10nF` *(47nF installed)* | GPIO 18 Audio Low-Pass Filter | `Capacitor_THT:C_Disc_D4.7mm_W2.5mm_P5.00mm` | 47nF Cap (~3.7 kHz LPF with R1/R7) |
| **C4** | `10uF` | Audio Input AC Coupling Capacitor | `Capacitor_THT:CP_Radial_D5.0mm_P2.00mm` | 10µF Radial Electrolytic |
| **C5** | `10uF` | LM386 Pin 7 BYPASS Ripple Filter | `Capacitor_THT:CP_Radial_D5.0mm_P2.00mm` | 10µF Radial Electrolytic |
| **C6** | `220uF` | LM386 Pin 5 VOUT Speaker Coupling | `Capacitor_THT:CP_Radial_D8.0mm_P3.80mm` | 220µF Radial Electrolytic |
| **R1** | `10Kohm` | Audio DAC Divider / Filter Series | `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |
| **R2** | `10Kohm` | MOSFET Gate Pull-Down (to GND) | `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |
| **R3** | `330ohm` | MOSFET Series Gate Resistor | `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |
| **R4** | `10Kohm` | Switch 1 Pull-Down (GPIO 34 to GND) | `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |
| **R5** | `10Kohm` | Switch 2 Pull-Down (GPIO 35 to GND) | `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |
| **R6** | `10Kohm` | Switch 3 Pull-Down (GPIO 39 to GND) | `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |
| **R7** | `1Kohm` | Audio DAC Divider Shunt (to GND) | `Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal` | 1/4W Axial Resistor (7.62mm pitch) |

---

## 9. Cabling & Enclosure Interconnect Standard

* **Panel-Mount Female Ribbon Cables (DuPont):**
  * Display (`J9`): 5-pin female cable to Adafruit HT16K33 board.
  * AC Dimmer (`J8`): 4-pin female cable to RobotDyn module.
  * Rotary Encoders (`J11`, `J12`): 5-pin female cables to KY-040 boards.
  * Toggle Switches (`J14`, `J15`, `J16`): 2-pin female cables soldered to SPST toggle switch lugs.
  * Speaker (`J7`): 2-pin female cable to 3W speaker.
* **Heavy-Gauge Screw Terminal Wiring (18–22 AWG Stranded):**
  * `J1`: 5V Input from Mean Well IRM-30-5ST output terminals.
  * `J10`: Motor wires directly to physical twin-bell clapper mechanism.
  * `J13`: Power leads to Qi wireless charging transmitter coil under top case lid.

---

## 10. Future Expansion: Smart Home Integration & Dual-Role IoT Architecture

To provide maximum flexibility and interoperability with commercial smart home products, the firmware architecture supports a **Dual-Role Smart Home Operating Model**:

```mermaid
flowchart TD
    subgraph Clock["ESP32 Sunrise Alarm Clock"]
        Core1["Core 1: Real-Time Engine (Zero-Cross AC Dimmer + Bedside I/O)"]
        Core0["Core 0: IoT Networking Stack (Wi-Fi, BLE, Web, MQTT)"]
    end

    subgraph Standalone["Scenario A: Standalone Smart Hub Mode (No Home Hub Exists)"]
        Core0 -->|Local HTTP / UDP / CoAP| Bulb1["Direct Wi-Fi Smart Bulbs (Shelly / WLED / Tuya)"]
        Core0 -->|ESP-NOW (<2ms latency)| CustomDaughter["Custom ESP32 Daughter Lamps"]
    end

    subgraph Managed["Scenario B: Managed Smart Node Mode (Central Home Hub Exists)"]
        Core0 <-->|MQTT / Home Assistant API / Matter| HA["Home Assistant / Apple Home / Matter Hub"]
        HA --> Bulbs["All Commercial Smart Lights (Philips Hue, IKEA TRÅDFRI, Lutron)"]
        HA --> Automations["Home Automations (Blinds, Thermostat, Morning Routines)"]
    end
```

### 1. Dual-Role Operation: Autonomous Hub vs. Managed Client
1. **Scenario A: Standalone Smart Hub Mode (No Home Hub Exists):**
   * When no central smart home hub exists in the user's home, the alarm clock acts as the **Primary Lighting Controller Hub**.
   * It directly pairs with and controls off-the-shelf commercial Wi-Fi smart bulbs (e.g. Shelly Duo, WLED controllers, Tasmota/Tuya local bulbs, or local Philips Hue bridges) via direct local HTTP/REST/UDP commands without needing any third-party cloud.
   * As the sunrise ramp progresses ($0 \to 100\%$), the clock dispatches brightness updates over the local Wi-Fi subnet so any paired bedside or bedroom smart bulbs track the sunrise curve in lockstep.
   * For custom secondary lamps, **ESP-NOW** provides ultra-low-latency ($<2\text{ms}$) peer-to-peer radio broadcast without router dependencies.

2. **Scenario B: Managed Smart Node Mode (Central Ecosystem Exists):**
   * When a home automation hub (such as **Home Assistant**, **Apple Home**, **Google Home**, or an **MQTT broker**) is present, the clock gracefully steps back to act as an **Edge Smart Peripheral Node**.
   * **State Publishing:** Publishes alarm states (`sunrise_ramp`, `alarm_ringing`, `disarmed`), current brightness, and remaining time. The central hub can then synchronize any generic smart light in the household (ceiling fixtures, accent strips, outdoor lights).
   * **Remote Control:** Accepts incoming commands to set alarm times, toggle the bedside reading lamp, or silence alarms remotely from a smartphone app.

### 2. Multi-Core Isolation & Anti-Flicker Protection
* All Wi-Fi, Bluetooth, web server, and MQTT network operations are strictly pinned to **Core 0 (PRO_CPU)**.
* High-precision AC zero-crossing interrupts and TRIAC phase-angle gate timing are pinned to **Core 1 (APP_CPU)** with hardware timer ISRs stored in internal SRAM (`IRAM_ATTR`).
* This guarantees that heavy network traffic, Wi-Fi beacon bursts, or smart bulb HTTP dispatches will **never induce microsecond jitter or visible LED flicker** on the local mains lamp.

### 3. Smartphone Web Configuration Portal
* An internal asynchronous web server (`ESPAsyncWebServer`) hosted on Core 0 allows the user to:
  * Adjust alarm times, durations (`SUNRISE_DURATION_MINS`, `AUDIO_RAMP_MINS`), and volume caps.
  * Preview, select, and customize mathematical sunrise curves (exponential, power, linear) without needing a USB cable or compiler.
  * Toggle between Standalone Hub Mode and Managed Node Mode.
