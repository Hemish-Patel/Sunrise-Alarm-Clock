/**
 * ============================================================================
 * @file AlarmManager.cpp
 * @brief Implementation of the AlarmManager class for Bell Motor, DFPlayer Audio,
 *        and Flash-Persisted Alarm Configuration.
 * ============================================================================
 */

#include "AlarmManager.h"
#include "BirdAudioData.h"

static volatile bool s_directPlaying = false;
static volatile bool s_directLoop = true;
static volatile uint32_t s_directIndex = 0;
static volatile uint8_t s_directVolume = 15;
static volatile uint8_t s_interpPhase = 0;
static volatile uint16_t s_dcBias = 0;
static hw_timer_t* s_audioTimer = nullptr;
static const uint8_t s_audioLedcCh = 7;      // High-speed Group 0, Ch 7, Timer 3 (isolated from analogWrite on GPIO 27)
static const uint32_t s_audioPwmFreq = 78125; // Exact 80 MHz / 1024 ultrasonic carrier
static const uint8_t s_audioPwmBits = 10;     // 10-bit resolution (0..1023)

void IRAM_ATTR onDirectAudioTimerISR() {
    if (!s_directPlaying || s_directVolume == 0) {
        if (s_dcBias > 0) {
            s_dcBias = (s_dcBias > 2) ? (s_dcBias - 2) : 0;
            ledcWrite(s_audioLedcCh, s_dcBias);
        }
        return;
    }

    if (s_dcBias < 512) {
        uint16_t nextBias = s_dcBias + 2;
        s_dcBias = (nextBias > 512) ? 512 : nextBias;
    }

    uint32_t idx = s_directIndex;
    uint8_t s0 = BIRD_AUDIO_DATA[idx];
    uint8_t sample8 = s0;

    if (s_interpPhase == 0) {
        s_interpPhase = 1;
    } else {
        uint32_t nextIdx = idx + 1;
        if (nextIdx >= BIRD_AUDIO_LEN) {
            nextIdx = s_directLoop ? 0 : idx;
        }
        sample8 = (uint8_t)(((uint16_t)s0 + (uint16_t)BIRD_AUDIO_DATA[nextIdx]) >> 1);
        s_interpPhase = 0;
        s_directIndex = idx + 1;
        if (s_directIndex >= BIRD_AUDIO_LEN) {
            if (s_directLoop) {
                s_directIndex = 0;
            } else {
                s_directPlaying = false;
            }
        }
    }

    int32_t scaled = (((int32_t)sample8 - 128) * (int32_t)s_directVolume * 4) / 30;
    if (s_dcBias < 512) {
        scaled = (scaled * (int32_t)s_dcBias) >> 9;
    }
    int32_t duty = (int32_t)s_dcBias + scaled;
    if (duty < 0) duty = 0;
    if (duty > 1023) duty = 1023;
    ledcWrite(s_audioLedcCh, (uint32_t)duty);
}

AlarmManager::AlarmManager()
    : _bellPin(27),
      _bellActive(false),
      _burstState(false),
      _kickstarting(false),
      _lastCadenceMillis(0),
      _dutyPercent(30),
      _directAudioMode(false),
      _audioConnected(false),
      _audioActive(false),
      _loopAudio(false),
      _currentTrack(1),
      _volume(15),       // Safe default volume for USB power
      _alarmHour(7),     // Default: 07:00 AM
      _alarmMinute(0) {
    memset(_alarmTimeBuffer, 0, sizeof(_alarmTimeBuffer));
}

void AlarmManager::init(uint8_t bellPin) {
    _bellPin = bellPin;
    pinMode(_bellPin, OUTPUT);
    analogWrite(_bellPin, 0); // Ensure MOSFET Gate is grounded (OFF) on boot
    _bellActive = false;
    _burstState = false;

    // Load saved alarm time from ESP32 Flash memory (Preferences / NVS)
    _prefs.begin("alarm_cfg", false);
    _alarmHour = _prefs.getUChar("alarm_h", 7);   // Default: 07:00 AM
    _alarmMinute = _prefs.getUChar("alarm_m", 0);
    _prefs.end();
}

void AlarmManager::setAlarmTime(uint8_t hour, uint8_t minute) {
    _alarmHour = hour % 24;
    _alarmMinute = minute % 60;

    // Persist new alarm time to Flash memory
    _prefs.begin("alarm_cfg", false);
    _prefs.putUChar("alarm_h", _alarmHour);
    _prefs.putUChar("alarm_m", _alarmMinute);
    _prefs.end();
}

const char* AlarmManager::getFormattedAlarmTime(bool format12Hour) {
    if (format12Hour) {
        uint8_t h12 = _alarmHour % 12;
        if (h12 == 0) h12 = 12;
        snprintf(_alarmTimeBuffer, sizeof(_alarmTimeBuffer), "%02d:%02d %s",
                 h12, _alarmMinute, (_alarmHour >= 12) ? "PM" : "AM");
    } else {
        snprintf(_alarmTimeBuffer, sizeof(_alarmTimeBuffer), "%02d:%02d",
                 _alarmHour, _alarmMinute);
    }
    return _alarmTimeBuffer;
}

void AlarmManager::getSunriseStartTime(uint16_t durationMinutes, uint8_t &sunriseHour, uint8_t &sunriseMinute) const {
    int alarmTotalMins = _alarmHour * 60 + _alarmMinute;
    // Calculate start time, with wrap-around across midnight
    int sunriseTotalMins = (alarmTotalMins - (int)durationMinutes + 1440) % 1440;
    sunriseHour = (uint8_t)(sunriseTotalMins / 60);
    sunriseMinute = (uint8_t)(sunriseTotalMins % 60);
}

int AlarmManager::getMinutesUntilAlarm(uint8_t currentHour, uint8_t currentMinute) const {
    int currentMins = currentHour * 60 + currentMinute;
    int alarmMins = _alarmHour * 60 + _alarmMinute;
    return (alarmMins - currentMins + 1440) % 1440;
}

uint8_t AlarmManager::calculateSunriseBrightness(float t) const {
    // ------------------------------------------------------------------------
    // CUSTOM SUNRISE LIGHT CURVE:
    // t: minutes elapsed into the sunrise sequence (0 <= t <= SUNRISE_DURATION_MINS)
    // Formula: starts at ~0.5% and curves exponentially up to 100% at t = 30
    // ------------------------------------------------------------------------
    float raw = 0.5f * exp(0.176f * t);

    // Automatic clamping to configured bounds
    if (raw < SUNRISE_MIN_BRIGHTNESS) raw = SUNRISE_MIN_BRIGHTNESS;
    if (raw > SUNRISE_MAX_BRIGHTNESS) raw = SUNRISE_MAX_BRIGHTNESS;

    return (uint8_t)round(raw);
}

uint8_t AlarmManager::calculateAudioVolume(float t) const {
    // ------------------------------------------------------------------------
    // CUSTOM AUDIO VOLUME CURVE:
    // t: minutes elapsed into audio window (0 <= t <= AUDIO_RAMP_MINS)
    // Formula: linear rise of ~2.6 steps/min (at t=0 -> 2, at t=5 -> 15)
    // ------------------------------------------------------------------------
    float raw = 2.0f + 2.6f * t;

    // Automatic clamping to configured bounds
    if (raw < AUDIO_MIN_VOLUME) raw = AUDIO_MIN_VOLUME;
    if (raw > AUDIO_MAX_VOLUME) raw = AUDIO_MAX_VOLUME;

    return (uint8_t)round(raw);
}

static bool probeDfPlayerFrame(const char* label, const uint8_t frame[10], bool verbose, bool& outEchoDetected) {
    while (Serial2.available()) {
        Serial2.read();
    }

    Serial2.write(frame, 10);
    delay(150);

    uint8_t rxBuf[64];
    size_t rxLen = 0;
    while (Serial2.available() && rxLen < sizeof(rxBuf)) {
        rxBuf[rxLen++] = (uint8_t)Serial2.read();
    }
    while (Serial2.available()) {
        Serial2.read(); // Drain any excess bytes beyond buffer
    }

    if (verbose) {
        Serial.printf(" [RAW %s] RX bytes: ", label);
        if (rxLen == 0) {
            Serial.print("(none)");
        } else {
            for (size_t i = 0; i < rxLen; i++) {
                Serial.printf("%02X ", rxBuf[i]);
            }
        }
        Serial.println();
    }

    if (rxLen == 0) {
        return false;
    }

    if (rxLen == 10 && memcmp(rxBuf, frame, 10) == 0) {
        outEchoDetected = true;
        if (verbose) {
            Serial.println(" [FAIL] TX/RX LOOPBACK ECHO DETECTED (GPIO 16 & GPIO 17 shorted!)");
        }
        return false;
    }

    return (rxLen >= 10 && rxBuf[0] == 0x7E && rxBuf[rxLen - 1] == 0xEF);
}

static const uint8_t DF_QUERY_STATUS_FRAME[10] = {0x7E, 0xFF, 0x06, 0x42, 0x00, 0x00, 0x00, 0xFE, 0xB9, 0xEF};
static const uint8_t DF_QUERY_FILES_FRAME[10]  = {0x7E, 0xFF, 0x06, 0x48, 0x00, 0x00, 0x00, 0xFE, 0xB3, 0xEF};

bool AlarmManager::initAudio(uint8_t rxPin, uint8_t txPin) {
    // Start HardwareSerial2 on designated pins (GPIO 16 RX2, GPIO 17 TX2)
    Serial2.begin(9600, SERIAL_8N1, rxPin, txPin);
    delay(1000); // Give DFPlayer & MicroSD card time to power-on and mount

    // Drain any garbage bytes on the UART RX line from power-up
    while (Serial2.available()) {
        Serial2.read();
    }

    // Initialize without ACK or software reset (prevents reset lockups on clones)
    _dfplayer.setTimeOut(500);
    _dfplayer.begin(Serial2, /*isACK = */false, /*doReset = */false);

    // Explicitly select SD card playback device (includes 200ms delay inside library)
    _dfplayer.outputDevice(DFPLAYER_DEVICE_SD);

    // Set initial volume over TX2 (GPIO 17)
    _dfplayer.volume(_volume);
    delay(100);

    // Quietly verify genuine, non-echoed DFPlayer UART response before reporting READY
    bool echoDetected = false;
    bool gotStatus = probeDfPlayerFrame("Query Status (0x42)", DF_QUERY_STATUS_FRAME, false, echoDetected);
    bool gotFiles = false;
    if (!gotStatus) {
        delay(40);
        gotFiles = probeDfPlayerFrame("Query SD Files (0x48)", DF_QUERY_FILES_FRAME, false, echoDetected);
    }

    _audioConnected = (gotStatus || gotFiles);

    if (_audioConnected) {
        Serial.printf(" [DFPlayer] Real UART Handshake OK! Set Vol=%u\n", _volume);
    } else if (echoDetected) {
        Serial.println(" [DFPlayer] TX/RX loopback echo detected (GPIO 16 & 17 shorted) - OFFLINE.");
    } else {
        Serial.println(" [DFPlayer] No valid reply from DFPlayer Mini - OFFLINE.");
    }

    return _audioConnected;
}

bool AlarmManager::initDirectAudio(uint8_t speakerPin) {
    s_directPlaying = false;
    s_directIndex = 0;
    s_interpPhase = 0;
    s_dcBias = 0;
    s_directVolume = _volume;

    ledcSetup(s_audioLedcCh, s_audioPwmFreq, s_audioPwmBits);
    ledcAttachPin(speakerPin, s_audioLedcCh);
    ledcWrite(s_audioLedcCh, 0);

    if (s_audioTimer == nullptr) {
        s_audioTimer = timerBegin(0, 80, true);
        timerAttachInterrupt(s_audioTimer, &onDirectAudioTimerISR, false);
        timerAlarmWrite(s_audioTimer, 1000000 / (BIRD_AUDIO_SAMPLE_RATE * 2), true);
        timerAlarmEnable(s_audioTimer);
    }

    _directAudioMode = true;
    _audioConnected = true;
    _audioActive = false;
    return true;
}

bool AlarmManager::runAudioDiagnostics() {
    if (_directAudioMode) {
        Serial.println("\n--- [ESP32 Direct Flash Audio Status (GPIO 18 10-bit 78kHz PWM DAC, 2x interp)] ---");
        Serial.printf(" [READY] Mode: Native Flash PCM (%lu Hz, %.1fs Track 2 loop)\n",
                      (unsigned long)BIRD_AUDIO_SAMPLE_RATE,
                      (float)BIRD_AUDIO_LEN / (float)BIRD_AUDIO_SAMPLE_RATE);
        Serial.printf("         Volume: %u / 30 | Playback: %s\n",
                      _volume, s_directPlaying ? "PLAYING" : "IDLE");
        Serial.println("------------------------------------------------------------------\n");
        return true;
    }

    Serial.println("\n--- [DFPlayer UART2 Hardware Diagnostic (GPIO 16 RX / GPIO 17 TX)] ---");

    bool echoDetected = false;
    bool gotStatus = probeDfPlayerFrame("Query Status (0x42)", DF_QUERY_STATUS_FRAME, true, echoDetected);
    delay(40);
    bool gotFiles  = probeDfPlayerFrame("Query SD Files (0x48)", DF_QUERY_FILES_FRAME, true, echoDetected);

    _audioConnected = (gotStatus || gotFiles);

    if (_audioConnected) {
        Serial.println(" [PASS] Genuine DFPlayer Mini response received on UART2!");
        Serial.println("----------------------------------------------------------------------\n");
    } else if (echoDetected) {
        Serial.println(" [FAIL] TX/RX loopback echo detected — module is NOT responding.");
        Serial.println("        Separate GPIO 16 (RX2) and GPIO 17 (TX2) and verify DFPlayer wiring.");
        Serial.println("----------------------------------------------------------------------\n");
    } else {
        Serial.println(" [FAIL] No valid DFPlayer reply received on UART2.");
        Serial.println("        Check 5V on VCC, GND, TX->GPIO16, and GPIO17->1k->RX.");
        Serial.println("----------------------------------------------------------------------\n");
    }

    return _audioConnected;
}

void AlarmManager::setDutyPercent(uint8_t percent) {
    if (percent > 100) percent = 100;
    _dutyPercent = percent;

    // If currently actively in a burst (and past kickstart), update the live output
    if (_bellActive && _burstState && !_kickstarting) {
        uint8_t pwmValue = (uint8_t)((_dutyPercent * 255) / 100);
        analogWrite(_bellPin, pwmValue);
    }
}

void AlarmManager::startBell() {
    if (_dutyPercent == 0) {
        _dutyPercent = 5;
    }

    _bellActive = true;
    _burstState = true;
    _kickstarting = true;
    _lastCadenceMillis = millis();

    // Fire high-torque 80% PWM kickstart pulse to overcome static friction
    uint8_t kickPwm = (uint8_t)((KICKSTART_DUTY_PERCENT * 255) / 100);
    analogWrite(_bellPin, kickPwm);
}

void AlarmManager::stopBell() {
    _bellActive = false;
    _burstState = false;
    _kickstarting = false;
    analogWrite(_bellPin, 0); // Force MOSFET fully off
}

void AlarmManager::toggleBell() {
    if (_bellActive) {
        stopBell();
    } else {
        startBell();
    }
}

void AlarmManager::playTrack(uint16_t trackNumber, bool loop) {
    _audioActive = true;
    _loopAudio = loop;
    _currentTrack = trackNumber;

    if (_directAudioMode) {
        s_directPlaying = false;
        s_directIndex = 0;
        s_interpPhase = 0;
        s_directLoop = loop;
        s_directVolume = _volume;
        s_directPlaying = true;
        return;
    }

    _dfplayer.volume(_volume);
    delay(60); // Required inter-command delay for DFPlayer UART parser
    _dfplayer.play(trackNumber); // Universal 0x03 command (compatible with YX5200 & clones)
}

void AlarmManager::stopAudio() {
    _audioActive = false;
    _loopAudio = false;

    if (_directAudioMode) {
        s_directPlaying = false;
        return;
    }

    _dfplayer.stop();
}

void AlarmManager::setVolume(uint8_t volume) {
    if (volume > 30) volume = 30;
    // Prevent flooding the 9600-baud UART bus if volume has not changed!
    if (volume == _volume) return;
    _volume = volume;

    if (_directAudioMode) {
        s_directVolume = _volume;
        return;
    }

    if (_audioConnected) {
        _dfplayer.volume(_volume);
    }
}

void AlarmManager::update() {
    // ------------------------------------------------------------------------
    // 1. Bell Motor Cadence Timing
    // ------------------------------------------------------------------------
    if (_bellActive) {
        uint32_t currentMillis = millis();

        if (_burstState) {
            // Drop from 80% kickstart pulse to target running duty after 80ms
            if (_kickstarting && (currentMillis - _lastCadenceMillis >= KICKSTART_DURATION_MS)) {
                _kickstarting = false;
                uint8_t pwmValue = (uint8_t)((_dutyPercent * 255) / 100);
                analogWrite(_bellPin, pwmValue);
            }

            // In ringing burst: check if burst duration has elapsed
            if (currentMillis - _lastCadenceMillis >= BURST_DURATION_MS) {
                _burstState = false; // Transition to pause
                _kickstarting = false;
                _lastCadenceMillis = currentMillis;
                analogWrite(_bellPin, 0); // Turn off MOSFET for pause
            }
        } else {
            // In rest pause: check if pause duration has elapsed
            if (currentMillis - _lastCadenceMillis >= PAUSE_DURATION_MS) {
                _burstState = true; // Transition back to ringing burst
                _kickstarting = true;
                _lastCadenceMillis = currentMillis;
                uint8_t kickPwm = (uint8_t)((KICKSTART_DUTY_PERCENT * 255) / 100);
                analogWrite(_bellPin, kickPwm); // Fire 80ms kickstart pulse
            }
        }
    }

    if (_directAudioMode) {
        _audioActive = s_directPlaying;
        return;
    }

    // ------------------------------------------------------------------------
    // 2. DFPlayer UART Message Processing (Non-blocking status & diagnostics)
    // ------------------------------------------------------------------------
    if (_audioConnected && _dfplayer.available()) {
        uint8_t type = _dfplayer.readType();
        int value = _dfplayer.read();

        switch (type) {
            case TimeOut:
                Serial.println(F(" [DFPlayer] Serial Timeout"));
                break;
            case WrongStack:
                Serial.println(F(" [DFPlayer] Stack Wrong"));
                break;
            case DFPlayerCardInserted:
                Serial.println(F(" [DFPlayer] >>> MicroSD Card Inserted! <<<"));
                break;
            case DFPlayerCardRemoved:
                Serial.println(F(" [DFPlayer] >>> MicroSD Card Removed! <<<"));
                _audioActive = false;
                break;
            case DFPlayerCardOnline:
                Serial.println(F(" [DFPlayer] >>> MicroSD Card Online & Ready! <<<"));
                break;
            case DFPlayerPlayFinished:
                Serial.printf(" [DFPlayer] Track #%d playback finished.\n", value);
                if (_audioActive && _loopAudio) {
                    Serial.printf(" [DFPlayer] Seamlessly looping Track #%d...\n", _currentTrack);
                    _dfplayer.play(_currentTrack);
                } else {
                    _audioActive = false;
                }
                break;
            case DFPlayerError:
                Serial.print(F(" [DFPlayer Status] "));
                switch (value) {
                    case Busy:
                        Serial.println(F("Card not found / Module Busy"));
                        break;
                    case Sleeping:
                        Serial.println(F("Sleeping"));
                        break;
                    case SerialWrongStack:
                        Serial.println(F("Serial Wrong Stack"));
                        break;
                    case CheckSumNotMatch:
                        Serial.println(F("Checksum Mismatch"));
                        break;
                    case FileIndexOut:
                        Serial.println(F("File Index Out of Bounds"));
                        break;
                    case FileMismatch:
                        Serial.println(F("File Mismatch / Not Found"));
                        break;
                    case Advertise:
                        Serial.println(F("In Advertise"));
                        break;
                    default:
                        Serial.printf("Status Code: %d\n", value);
                        break;
                }
                break;
            default:
                break;
        }
    }
}
