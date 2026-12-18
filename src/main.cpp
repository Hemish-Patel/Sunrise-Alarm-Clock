#include <Arduino.h>
#include "TimeManager.h"
#include "InputManager.h"
#include "AlarmManager.h"
#include "DisplayManager.h"
#include "LightController.h"

TimeManager timeManager;
InputManager inputManager;
AlarmManager alarmManager;
DisplayManager displayManager;
LightController lightController;

uint32_t lastPrintMillis = 0;
bool rtcConnected = false;

enum class UiMode {
    CLOCK_IDLE,
    OVERLAY_LIGHT,
    OVERLAY_DISP,
    SET_ALARM_HOUR,
    SET_ALARM_MIN,
    SET_CLOCK_HOUR,
    SET_CLOCK_MIN,
    SET_TIME_FORMAT
};

static uint8_t wrapAdjust(uint8_t value, int delta, int modulo) {
    int v = ((int)value + delta) % modulo;
    if (v < 0) v += modulo;
    return (uint8_t)v;
}

static void renderDisplayTime(uint8_t hour24, uint8_t minute, bool colon,
                              bool blinkHours, bool blinkMinutes, bool blinkOn) {
    bool use24h = displayManager.is24Hour();
    uint8_t displayHour = hour24;
    bool showPmDot = false;

    if (!use24h) {
        showPmDot = (hour24 >= 12);
        displayHour = hour24 % 12;
        if (displayHour == 0) displayHour = 12;
    }

    displayManager.showTime(displayHour, minute, colon, use24h,
                            blinkHours, blinkMinutes, blinkOn, showPmDot);
}

void setup() {
    Serial.begin(115200);
    delay(1000);

    Serial.println("\n==========================================");
    Serial.println("       Sunrise Alarm Clock - Booting      ");
    Serial.println("==========================================");

    // 1. Initialize TimeManager (DS3231 RTC on GPIO 21 SDA, GPIO 22 SCL)
    if (!timeManager.init(21, 22)) {
        Serial.println(" [WARNING] DS3231 RTC not found — running without RTC (bench-test mode).");
        rtcConnected = false;
    } else {
        rtcConnected = true;
        Serial.println(" [+] TimeManager initialized successfully!");
    }

    // 2. Initialize InputManager (Rotary Encoders on GPIO 25, 32, 33 and GPIO 4, 13, 23)
    inputManager.init();
    Serial.println(" [+] InputManager initialized successfully!");

    // 3. Initialize AlarmManager (MOSFET Gate on GPIO 27)
    alarmManager.init(27);
    Serial.println(" [+] AlarmManager initialized on GPIO 27!");
    alarmManager.setDutyPercent(30); // Default 30% duty cycle for bell motor
    Serial.printf(" [+] Default Bell PWM Duty Cycle: %d%% (~1.5V average from 5V)\n", alarmManager.getDutyPercent());

    // 4. Initialize DisplayManager (Adafruit 1.2" HT16K33 on shared I2C 0x70)
    if (!displayManager.init(0x70)) {
        Serial.println(" [WARNING] Adafruit 1.2\" Display not found at 0x70! Check wiring / I2C lines.");
    } else {
        Serial.printf(" [+] DisplayManager initialized at 0x70 (Brightness: %u/15, Format: %s)\n",
                      displayManager.getBrightness(), displayManager.is24Hour() ? "24H" : "12H");
    }

    // 5. Initialize Direct ESP32 Bird Audio (GPIO 18 Sigma-Delta DAC)
    if (!alarmManager.initDirectAudio(18)) {
        Serial.println(" [WARNING] Direct ESP32 Bird Audio failed to initialize on GPIO 18!");
    } else {
        Serial.println(" [+] Direct ESP32 Bird Audio initialized on GPIO 18 (Sigma-Delta DAC, 10 kHz)!");
        Serial.printf(" [+] Default Audio Volume: %d / 30\n", alarmManager.getVolume());
    }
    alarmManager.runAudioDiagnostics();

    // 6. Initialize AC TRIAC LightController on Core 1 (GPIO 36 Z-C, GPIO 26 Gate, Timer 1)
    lightController.init(36, 26);
    Serial.println(" [+] LightController initialized on GPIO 36 (Z-C) / GPIO 26 (TRIAC Gate, UK 50Hz Timer 1)!");

    // 7. Display Loaded Alarm Configuration from Flash
    uint8_t sHour, sMin;
    alarmManager.getSunriseStartTime(30, sHour, sMin); // 30 mins prior
    Serial.printf(" [+] Loaded Alarm Time (from Flash): %s\n", alarmManager.getFormattedAlarmTime(true));
    Serial.printf(" [+] Sunrise Light Ramp triggers 30m prior at: %02d:%02d\n", sHour, sMin);

    Serial.println("------------------------------------------");
    Serial.println(" [Controls]:");
    Serial.println("  - Turn Knob 1       : Manual Lamp Brightness (0 - 100%)");
    Serial.println("  - Click Knob 1      : Toggle Bedside Lamp ON / OFF");
    Serial.println("  - Turn Knob 2       : Display Brightness (0 - 15)");
    Serial.println("  - Short-Click Knob 2: Set Alarm (Hour -> Min -> Save)");
    Serial.println("  - Hold Knob 2 (1.5s): Set Clock (Hour -> Min -> 12H/24H -> Save)");
    Serial.println("  - Switch 1 / 2 / 3  : Arm/Disarm Light / Audio / Bell");
    Serial.println("  - Serial 'b'        : Toggle Bell Alarm Cadence ON / OFF (2s ring / 1s pause)");
    Serial.println("  - Serial 'p'        : Toggle Speaker Bird Audio ON / OFF");
    Serial.println("  - Serial '+' / '-'  : Adjust Speaker Volume (0 - 30)");
    Serial.println("  - Serial 's'        : Stop Bell & Speaker Immediately");
    Serial.println("  - Serial '5'-'40'   : Set Bell PWM Duty % (e.g. 25 = ~1.5V on 6V batteries)");
    Serial.println("------------------------------------------\n");
}




// Main loop() function: Non-blocking UI state machine, inputs, display, and alarm engine
void loop() {
    static const uint32_t OVERLAY_TIMEOUT_MS = 1500;
    static const uint32_t MENU_TIMEOUT_MS    = 10000;

    // UI & Bedside Lamp State
    static UiMode uiMode = UiMode::CLOCK_IDLE;
    static uint8_t currentLightBrightness = 0;
    static uint8_t lastOnLightBrightness = 60;
    static uint8_t editHour = 7;
    static uint8_t editMin = 0;
    static bool edit24h = false;
    static uint32_t uiLastActionMillis = 0;
    static bool dispBrightDirty = false;
    static uint32_t dispBrightLastChangeMillis = 0;

    // Non-blocking subsystem updates
    if (rtcConnected) {
        timeManager.update();
    }
    inputManager.update();
    alarmManager.update();

    uint32_t currentMillis = millis();

    // Read input events once per loop iteration
    int delta1     = inputManager.getEncoder1Delta();
    int delta2     = inputManager.getEncoder2Delta();
    bool btn1Click = inputManager.isButton1Clicked();
    bool btn2Click = inputManager.isButton2Clicked();
    bool btn2Long  = inputManager.isButton2LongPressed();
    bool forceDisplayRefresh = false;

    // ------------------------------------------------------------------------
    // Physical Bedside UI & Menu State Machine
    // ------------------------------------------------------------------------
    bool isNormalMode = (uiMode == UiMode::CLOCK_IDLE ||
                         uiMode == UiMode::OVERLAY_LIGHT ||
                         uiMode == UiMode::OVERLAY_DISP);

    if (isNormalMode) {
        if (delta1 != 0) {
            int newB = (int)currentLightBrightness + delta1 * 5;
            if (newB < 0) newB = 0;
            if (newB > 100) newB = 100;
            currentLightBrightness = (uint8_t)newB;
            if (currentLightBrightness > 0) {
                lastOnLightBrightness = currentLightBrightness;
            }
            lightController.setBrightness(currentLightBrightness);
            uiMode = UiMode::OVERLAY_LIGHT;
            uiLastActionMillis = currentMillis;
            forceDisplayRefresh = true;
            Serial.printf(" *** [LAMP] Brightness: %u%% ***\n", currentLightBrightness);
        }

        if (btn1Click) {
            if (currentLightBrightness > 0) {
                currentLightBrightness = 0;
                Serial.println(" *** [LAMP] Toggled OFF (0%) ***");
            } else {
                currentLightBrightness = (lastOnLightBrightness > 0) ? lastOnLightBrightness : 60;
                Serial.printf(" *** [LAMP] Toggled ON (%u%%) ***\n", currentLightBrightness);
            }
            lightController.setBrightness(currentLightBrightness);
            uiMode = UiMode::OVERLAY_LIGHT;
            uiLastActionMillis = currentMillis;
            forceDisplayRefresh = true;
        }

        if (delta2 != 0) {
            int newDispB = (int)displayManager.getBrightness() + delta2;
            if (newDispB < 0) newDispB = 0;
            if (newDispB > 15) newDispB = 15;
            displayManager.setBrightness((uint8_t)newDispB);
            dispBrightDirty = true;
            dispBrightLastChangeMillis = currentMillis;
            uiMode = UiMode::OVERLAY_DISP;
            uiLastActionMillis = currentMillis;
            forceDisplayRefresh = true;
            Serial.printf(" *** [DISPLAY] Brightness: %d / 15 ***\n", newDispB);
        }

        if (btn2Long) {
            editHour = timeManager.getHour24();
            editMin  = timeManager.getMinute();
            edit24h  = displayManager.is24Hour();
            uiMode = UiMode::SET_CLOCK_HOUR;
            uiLastActionMillis = currentMillis;
            inputManager.clearDeltas();
            forceDisplayRefresh = true;
            Serial.printf(" >>> [MENU] Set Clock Hours (%02u:%02u) <<<\n", editHour, editMin);
        } else if (btn2Click) {
            editHour = alarmManager.getAlarmHour();
            editMin  = alarmManager.getAlarmMinute();
            uiMode = UiMode::SET_ALARM_HOUR;
            uiLastActionMillis = currentMillis;
            inputManager.clearDeltas();
            forceDisplayRefresh = true;
            Serial.printf(" >>> [MENU] Set Alarm Hours (%s) <<<\n",
                          alarmManager.getFormattedAlarmTime(!displayManager.is24Hour()));
        }
    } else {
        // Menu Edit Mode (Knob 2 or Knob 1 can adjust active field)
        int menuDelta = delta2 + delta1;
        if (menuDelta != 0 || btn1Click || btn2Click || btn2Long) {
            uiLastActionMillis = currentMillis;
            forceDisplayRefresh = true;
        }

        if (currentMillis - uiLastActionMillis >= MENU_TIMEOUT_MS) {
            uiMode = UiMode::CLOCK_IDLE;
            forceDisplayRefresh = true;
            Serial.println(" >>> [MENU] Timeout -> Returned to Clock <<<");
        } else {
            switch (uiMode) {
                case UiMode::SET_ALARM_HOUR:
                    if (menuDelta != 0) {
                        editHour = wrapAdjust(editHour, menuDelta, 24);
                        Serial.printf(" >>> [SET ALARM] Hour: %02u:%02u <<<\n", editHour, editMin);
                    }
                    if (btn2Click) {
                        uiMode = UiMode::SET_ALARM_MIN;
                        Serial.printf(" >>> [MENU] Set Alarm Minutes (%02u:%02u) <<<\n", editHour, editMin);
                    } else if (btn1Click) {
                        alarmManager.setAlarmTime(editHour, editMin);
                        uiMode = UiMode::CLOCK_IDLE;
                        Serial.printf(" >>> [SET ALARM] Saved Alarm: %s <<<\n",
                                      alarmManager.getFormattedAlarmTime(!displayManager.is24Hour()));
                    }
                    break;

                case UiMode::SET_ALARM_MIN:
                    if (menuDelta != 0) {
                        editMin = wrapAdjust(editMin, menuDelta, 60);
                        Serial.printf(" >>> [SET ALARM] Minute: %02u:%02u <<<\n", editHour, editMin);
                    }
                    if (btn2Click || btn1Click) {
                        alarmManager.setAlarmTime(editHour, editMin);
                        uiMode = UiMode::CLOCK_IDLE;
                        Serial.printf(" >>> [SET ALARM] Saved Alarm: %s <<<\n",
                                      alarmManager.getFormattedAlarmTime(!displayManager.is24Hour()));
                    }
                    break;

                case UiMode::SET_CLOCK_HOUR:
                    if (menuDelta != 0) {
                        editHour = wrapAdjust(editHour, menuDelta, 24);
                        Serial.printf(" >>> [SET CLOCK] Hour: %02u:%02u <<<\n", editHour, editMin);
                    }
                    if (btn2Click) {
                        uiMode = UiMode::SET_CLOCK_MIN;
                        Serial.printf(" >>> [MENU] Set Clock Minutes (%02u:%02u) <<<\n", editHour, editMin);
                    } else if (btn1Click) {
                        uiMode = UiMode::CLOCK_IDLE;
                        Serial.println(" >>> [SET CLOCK] Cancelled <<<");
                    }
                    break;

                case UiMode::SET_CLOCK_MIN:
                    if (menuDelta != 0) {
                        editMin = wrapAdjust(editMin, menuDelta, 60);
                        Serial.printf(" >>> [SET CLOCK] Minute: %02u:%02u <<<\n", editHour, editMin);
                    }
                    if (btn2Click) {
                        DateTime now = timeManager.getCurrentTime();
                        timeManager.setTime(now.year(), now.month(), now.day(), editHour, editMin, 0);
                        uiMode = UiMode::SET_TIME_FORMAT;
                        Serial.printf(" >>> [SET CLOCK] Saved %02u:%02u -> Choose Format (%s) <<<\n",
                                      editHour, editMin, edit24h ? "24H" : "12H");
                    } else if (btn1Click) {
                        uiMode = UiMode::CLOCK_IDLE;
                        Serial.println(" >>> [SET CLOCK] Cancelled <<<");
                    }
                    break;

                case UiMode::SET_TIME_FORMAT:
                    if (menuDelta != 0) {
                        edit24h = !edit24h;
                        Serial.printf(" >>> [SET FORMAT] %s <<<\n", edit24h ? "24H" : "12H");
                    }
                    if (btn2Click || btn1Click) {
                        displayManager.setUse24Hour(edit24h);
                        uiMode = UiMode::CLOCK_IDLE;
                        Serial.printf(" >>> [SET FORMAT] Saved: %s <<<\n", edit24h ? "24H" : "12H");
                    }
                    break;

                default:
                    uiMode = UiMode::CLOCK_IDLE;
                    break;
            }
        }
    }

    // Auto-expire temporary light / display overlays after 1.5s
    if ((uiMode == UiMode::OVERLAY_LIGHT || uiMode == UiMode::OVERLAY_DISP) &&
        (currentMillis - uiLastActionMillis >= OVERLAY_TIMEOUT_MS)) {
        uiMode = UiMode::CLOCK_IDLE;
        forceDisplayRefresh = true;
    }

    // Debounced Flash save for display brightness (avoids NVS wear while turning knob)
    if (dispBrightDirty && (currentMillis - dispBrightLastChangeMillis >= 2000)) {
        displayManager.saveBrightnessToFlash();
        dispBrightDirty = false;
    }



    // ------------------------------------------------------------------------
    // Alarm Dismiss / Deactivation & Timeout State Variables
    // ------------------------------------------------------------------------
    static bool bellDismissed = false;
    static bool audioDismissed = false;
    static uint32_t bellStartMillis = 0;
    static uint32_t audioStartMillis = 0;

    // ------------------------------------------------------------------------
    // Non-blocking Serial Monitor Keyboard Commands (Bench Test Control)
    // ------------------------------------------------------------------------
    static char serialCmdBuf[8];
    static uint8_t serialCmdLen = 0;
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == 'b' || c == 'B' || c == 'a' || c == 'A') {
            serialCmdLen = 0;
            alarmManager.toggleBell();
            if (alarmManager.isBellActive()) {
                bellStartMillis = currentMillis;
                Serial.printf(" >>> [SERIAL] Bell Alarm Cadence -> STARTED (2s ON / 1s OFF, Duty: %u%%) <<<\n",
                              alarmManager.getDutyPercent());
            } else {
                bellStartMillis = 0;
                Serial.println(" >>> [SERIAL] Bell Alarm Cadence -> STOPPED <<<");
            }
        } else if (c == 'p' || c == 'P' || c == 'm' || c == 'M') {
            serialCmdLen = 0;
            if (alarmManager.isAudioActive()) {
                alarmManager.stopAudio();
                audioStartMillis = 0;
                Serial.println(" >>> [SERIAL] Speaker Bird Audio -> STOPPED <<<");
            } else {
                alarmManager.playTrack(2, true);
                audioStartMillis = currentMillis;
                Serial.printf(" >>> [SERIAL] Speaker Bird Audio -> PLAYING (Vol: %u/30) <<<\n",
                              alarmManager.getVolume());
            }
        } else if (c == '+' || c == '=' || c == '-') {
            serialCmdLen = 0;
            int nextVol = (int)alarmManager.getVolume() + ((c == '-') ? -2 : 2);
            if (nextVol < 0) nextVol = 0;
            if (nextVol > 30) nextVol = 30;
            alarmManager.setVolume((uint8_t)nextVol);
            Serial.printf(" >>> [SERIAL] Speaker Volume: %u / 30 <<<\n", alarmManager.getVolume());
        } else if (c == 's' || c == 'S') {
            serialCmdLen = 0;
            alarmManager.stopBell();
            alarmManager.stopAudio();
            bellStartMillis = 0;
            audioStartMillis = 0;
            Serial.println(" >>> [SERIAL] Bell & Speaker -> STOPPED <<<");
        } else if (c >= '0' && c <= '9') {
            if (serialCmdLen < sizeof(serialCmdBuf) - 1) {
                serialCmdBuf[serialCmdLen++] = c;
            }
        } else if (c == '\n' || c == '\r') {
            if (serialCmdLen > 0) {
                serialCmdBuf[serialCmdLen] = '\0';
                int val = atoi(serialCmdBuf);
                serialCmdLen = 0;
                if (val == 0) {
                    alarmManager.stopBell();
                    bellStartMillis = 0;
                    Serial.println(" >>> [SERIAL] Bell Alarm -> STOPPED <<<");
                } else if (val >= 5 && val <= 40) {
                    alarmManager.setDutyPercent((uint8_t)val);
                    Serial.printf(" >>> [SERIAL] Bell PWM Duty Cycle set to %d%% <<<\n", val);
                } else {
                    Serial.printf(" [SERIAL] Ignored duty %d%% (allowed range: 5-40%% for motor safety).\n", val);
                }
            }
        }
    }

    bool isAtAlarmTime = false;
    int minsUntilAlarm = 1439;
    if (rtcConnected) {
        isAtAlarmTime = (timeManager.getHour24() == alarmManager.getAlarmHour() &&
                         timeManager.getMinute() == alarmManager.getAlarmMinute());
        minsUntilAlarm = alarmManager.getMinutesUntilAlarm(timeManager.getHour24(), timeManager.getMinute());

        // Single-minute toggle reset: as soon as the alarm minute eclipses, clear bell dismissal!
        if (!isAtAlarmTime) {
            bellDismissed = false;
        }

        // Reset audio dismissal once outside the audio/alarm window
        if (minsUntilAlarm > AlarmManager::AUDIO_RAMP_MINS && !isAtAlarmTime) {
            audioDismissed = false;
            audioStartMillis = 0;
        }
    }

    // ------------------------------------------------------------------------
    // Switches State Change Detection (Immediate Feedback)
    // ------------------------------------------------------------------------
    static bool lastSw1 = inputManager.switchState(1);
    static bool lastSw2 = inputManager.switchState(2);
    static bool lastSw3 = inputManager.switchState(3);

    // Current switch states are read each loop iteration, compare to last known states
    bool curSw1 = inputManager.switchState(1);
    bool curSw2 = inputManager.switchState(2);
    bool curSw3 = inputManager.switchState(3);

    if (curSw1 != lastSw1) {
        lastSw1 = curSw1;
        Serial.printf(" *** [SWITCH 1 - Light Arm] -> %s ***\n", curSw1 ? "ARMED" : "DISARMED");
        // NOTE: Flipping Switch 1 down disarms future sunrise alarms, but does NOT turn off the physical lamp!
    }
    if (curSw2 != lastSw2) {
        lastSw2 = curSw2;
        Serial.printf(" *** [SWITCH 2 - Audio Arm] -> %s ***\n", curSw2 ? "ARMED" : "DISARMED");
        if (!curSw2) {
            if (alarmManager.isAudioActive()) {
                Serial.println(" >>> [AUDIO] Disarmed -> Stopping audio playback...");
                alarmManager.stopAudio();
            }
            if (isAtAlarmTime) {
                audioDismissed = true; // Dismissed for this alarm event; stays off if flipped back ON
            }
            audioStartMillis = 0;
        }
    }
    if (curSw3 != lastSw3) {
        lastSw3 = curSw3;
        Serial.printf(" *** [SWITCH 3 - Bell Arm]  -> %s ***\n", curSw3 ? "ARMED" : "DISARMED");
        if (!curSw3) {
            if (alarmManager.isBellActive()) {
                Serial.println(" >>> [BELL] Disarmed -> Stopping bell cadence...");
                alarmManager.stopBell();
            }
            if (isAtAlarmTime) {
                bellDismissed = true; // Prevents re-ringing if flipped back ON within this same minute!
            }
        }
    }

    // ------------------------------------------------------------------------
    // Display Update (Non-blocking, 100ms cadence + immediate input refresh)
    // ------------------------------------------------------------------------
    static uint32_t lastDisplayUpdate = 0;
    if (forceDisplayRefresh || (currentMillis - lastDisplayUpdate >= 100)) {
        lastDisplayUpdate = currentMillis;
        bool colon   = (currentMillis / 500) % 2 == 0; // 1-second period blinking colon
        bool blinkOn = (currentMillis / 300) % 2 == 0; // 300ms field blink in edit menus

        switch (uiMode) {
            case UiMode::CLOCK_IDLE:
                renderDisplayTime(timeManager.getHour24(), timeManager.getMinute(),
                                  colon, false, false, true);
                break;
            case UiMode::OVERLAY_LIGHT:
                displayManager.showLabeledValue('L', currentLightBrightness);
                break;
            case UiMode::OVERLAY_DISP:
                displayManager.showLabeledValue('d', displayManager.getBrightness());
                break;
            case UiMode::SET_ALARM_HOUR:
            case UiMode::SET_CLOCK_HOUR:
                renderDisplayTime(editHour, editMin, true, true, false, blinkOn);
                break;
            case UiMode::SET_ALARM_MIN:
            case UiMode::SET_CLOCK_MIN:
                renderDisplayTime(editHour, editMin, true, false, true, blinkOn);
                break;
            case UiMode::SET_TIME_FORMAT:
                displayManager.showFormatMode(edit24h);
                break;
        }
    }

    // Periodic time heartbeat every 2 seconds
    if (currentMillis - lastPrintMillis >= 2000) {
        lastPrintMillis = currentMillis;

        const char* audioStatusStr = alarmManager.isAudioActive() ? "PLAYING" : 
                                    (alarmManager.isAudioConnected() ? "READY" : "OFFLINE");

        if (rtcConnected) {
            Serial.printf("[RTC LIVE] %s | Time: %s (%02d:%02d %s) | SW[1,2,3]: [%d, %d, %d] | Bell: %s | Audio: %s | Light: %u%% | Z-C: %s\n",
                          timeManager.getFormattedDate(),
                          timeManager.getFormattedTime(),
                          timeManager.getHour12(),
                          timeManager.getMinute(),
                          timeManager.isPM() ? "PM" : "AM",
                          curSw1, curSw2, curSw3,
                          alarmManager.isBellActive() ? "ACTIVE" : "OFF",
                          audioStatusStr,
                          currentLightBrightness,
                          lightController.isMainsDetected() ? "50Hz" : "NONE");
        } else {
            Serial.printf("[BENCH MODE - NO RTC] Bell: %s (Duty: %u%%) | Audio: %s | Light: %u%% | Z-C: %s (Type 'b' to toggle bell)\n",
                          alarmManager.isBellActive() ? "ACTIVE (2s/1s)" : "OFF",
                          alarmManager.getDutyPercent(),
                          audioStatusStr,
                          currentLightBrightness,
                          lightController.isMainsDetected() ? "50Hz" : "NONE");
        }
    }

    // ------------------------------------------------------------------------
    // Sunrise & Alarm Timeline Engine (Non-blocking, requires RTC)
    // ------------------------------------------------------------------------
    if (rtcConnected) {
        // 1. Sunrise Light Ramp (Dynamic timing from SUNRISE_DURATION_MINS)
        if (minsUntilAlarm > 0 && minsUntilAlarm <= AlarmManager::SUNRISE_DURATION_MINS) {
            if (curSw1) { // Light switch is ARMED
                float t_light = (float)(AlarmManager::SUNRISE_DURATION_MINS - minsUntilAlarm);
                uint8_t calculatedBrightness = alarmManager.calculateSunriseBrightness(t_light);

                // Manual adjustment protection: only brighten, never dim if set higher manually!
                if (calculatedBrightness > currentLightBrightness) {
                    currentLightBrightness = calculatedBrightness;
                }

                static uint8_t lastReportedBrightness = 255;
                if (currentLightBrightness != lastReportedBrightness) {
                    lastReportedBrightness = currentLightBrightness;
                    Serial.printf(" >>> [SUNRISE LIGHT] t = %.0f min | Brightness: %u%% <<<\n", 
                                  t_light, currentLightBrightness);
                }
                lightController.setBrightness(currentLightBrightness);
            }
        }
        // When minsUntilAlarm == 0 or after, the math equation no longer runs and light locks at its peak.

        // 2. Audio Nature / Bird Sound Ramp (Dynamic timing from AUDIO_RAMP_MINS)
        if (minsUntilAlarm > 0 && minsUntilAlarm <= AlarmManager::AUDIO_RAMP_MINS) {
            if (curSw2 && !audioDismissed) { // Audio switch is ARMED and not dismissed
                float t_audio = (float)(AlarmManager::AUDIO_RAMP_MINS - minsUntilAlarm);
                uint8_t volume = alarmManager.calculateAudioVolume(t_audio);
                alarmManager.setVolume(volume);

                if (!alarmManager.isAudioActive()) {
                    Serial.printf(" >>> [SUNRISE AUDIO] Starting birds at vol %u (t = %.0f min) <<<\n", volume, t_audio);
                    alarmManager.playTrack(2, true); // Loop continuously
                    if (audioStartMillis == 0) audioStartMillis = millis();
                }
            }
        }

        // 3. Alarm Time Hit (0 mins remaining) -> Twin-Bell Clapper Motor Cadence & Audio Hold
        if (minsUntilAlarm == 0) {
            static uint8_t lastAlarmTriggerMinute = 255;
            if (timeManager.getMinute() != lastAlarmTriggerMinute) {
                lastAlarmTriggerMinute = timeManager.getMinute();
                Serial.printf(" >>> [ALARM TRIGGERED] Target time reached (%s)! <<<\n",
                              alarmManager.getFormattedAlarmTime(true));
            }

            // Bell motor cadence
            if (curSw3 && !bellDismissed) { // Bell switch is ARMED and not dismissed
                if (!alarmManager.isBellActive()) {
                    Serial.println(" >>> [ALARM BELL] Cadence motor clapper ringing! <<<");
                    alarmManager.startBell();
                    bellStartMillis = millis();
                }
            }

            // Audio: Keep birds playing on seamless loop at peak volume alongside bell if armed & not dismissed
            if (curSw2 && !audioDismissed) {
                alarmManager.setVolume(AlarmManager::AUDIO_MAX_VOLUME);
                if (!alarmManager.isAudioActive()) {
                    Serial.printf(" >>> [ALARM AUDIO] Playing birds at peak vol %u <<<\n", AlarmManager::AUDIO_MAX_VOLUME);
                    alarmManager.playTrack(2, true); // Loop continuously
                    if (audioStartMillis == 0) audioStartMillis = millis();
                }
            }
        }
    }

    // ------------------------------------------------------------------------
    // 4. Auto-Timeouts (5-minute safety shutoff for Bell & Audio)
    // ------------------------------------------------------------------------
    if (alarmManager.isBellActive() && bellStartMillis != 0 && (millis() - bellStartMillis >= AlarmManager::AUTO_SHUTOFF_MILLIS)) {
        Serial.println(" >>> [ALARM BELL] 5-minute timeout reached -> Auto stopped (still armed). <<<");
        alarmManager.stopBell();
        bellStartMillis = 0;
        bellDismissed = true; // Keep silenced for the rest of this alarm minute
    }

    if (alarmManager.isAudioActive() && audioStartMillis != 0 && (millis() - audioStartMillis >= AlarmManager::AUTO_SHUTOFF_MILLIS)) {
        Serial.println(" >>> [AUDIO] 5-minute timeout reached -> Auto stopped (still armed). <<<");
        alarmManager.stopAudio();
        audioDismissed = true;
    }
}
