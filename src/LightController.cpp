/**
 * ============================================================================
 * @file LightController.cpp
 * @brief Implementation of 50Hz AC Phase-Angle TRIAC Dimmer (Core 1 / Timer 1).
 * ============================================================================
 */

#include "LightController.h"

static volatile uint8_t s_gatePin = 26;
static volatile uint32_t s_delayUs = 0;      // 0 = lamp OFF
static volatile uint8_t s_timerPhase = 0;    // 0 = idle, 1 = phase delay, 2 = gate pulse
static volatile uint32_t s_lastZcUs = 0;
static volatile uint32_t s_zcCount = 0;
static hw_timer_t* s_dimmerTimer = nullptr;

static inline void IRAM_ATTR armDimmerTimer(uint8_t phase, uint32_t durationUs) {
    s_timerPhase = phase;
    timerWrite(s_dimmerTimer, 0);
    timerAlarmWrite(s_dimmerTimer, durationUs, false);
    timerAlarmEnable(s_dimmerTimer);
}

void IRAM_ATTR LightController::isrZeroCross() {
    uint32_t nowUs = micros();
    if ((uint32_t)(nowUs - s_lastZcUs) < ZC_BLANKING_US) {
        return; // Reject mains spikes / floating-pin chatter
    }

    s_lastZcUs = nowUs;
    s_zcCount++;
    digitalWrite(s_gatePin, LOW);

    if (s_dimmerTimer == nullptr) {
        s_timerPhase = 0;
        return;
    }

    uint32_t delayUs = s_delayUs;
    if (delayUs == 0) {
        s_timerPhase = 0;
        timerAlarmDisable(s_dimmerTimer);
        return;
    }

    armDimmerTimer(1, delayUs);
}

void IRAM_ATTR LightController::isrDimmerTimer() {
    if (s_timerPhase == 1) {
        digitalWrite(s_gatePin, HIGH);
        armDimmerTimer(2, GATE_PULSE_US);
    } else {
        digitalWrite(s_gatePin, LOW);
        s_timerPhase = 0;
        if (s_dimmerTimer != nullptr) {
            timerAlarmDisable(s_dimmerTimer);
        }
    }
}

LightController::LightController()
    : _zcPin(36),
      _gatePin(26),
      _brightness(0),
      _initialized(false) {
}

void LightController::init(uint8_t zcPin, uint8_t gatePin) {
    _zcPin = zcPin;
    _gatePin = gatePin;
    _brightness = 0;

    s_gatePin = gatePin;
    s_delayUs = 0;
    s_timerPhase = 0;
    s_lastZcUs = 0;
    s_zcCount = 0;

    pinMode(_gatePin, OUTPUT);
    digitalWrite(_gatePin, LOW);

    // GPIO 36 is input-only; RobotDyn board pulls Z-C up to 3.3V from J8
    pinMode(_zcPin, INPUT);

    if (s_dimmerTimer == nullptr) {
        // Timer 1 (1 MHz tick) on Core 1; Timer 0 is reserved for direct audio
        s_dimmerTimer = timerBegin(1, 80, true);
        timerAttachInterrupt(s_dimmerTimer, &isrDimmerTimer, false);
    }

    attachInterrupt(digitalPinToInterrupt(_zcPin), isrZeroCross, RISING);
    _initialized = true;
}

void LightController::setBrightness(uint8_t percent) {
    if (percent > 100) percent = 100;
    _brightness = percent;

    if (percent == 0) {
        s_delayUs = 0;
        if (_initialized) {
            digitalWrite(_gatePin, LOW);
        }
        return;
    }

    // Map 1-100% inversely across [MAX_DELAY_US .. MIN_DELAY_US]
    uint32_t delayUs = MAX_DELAY_US - (((uint32_t)(percent - 1) * (MAX_DELAY_US - MIN_DELAY_US)) / 99U);
    s_delayUs = delayUs;
}

bool LightController::isMainsDetected() const {
    return (s_zcCount > 0) && ((uint32_t)(micros() - s_lastZcUs) < 250000UL);
}

uint32_t LightController::getZeroCrossCount() const {
    return s_zcCount;
}
