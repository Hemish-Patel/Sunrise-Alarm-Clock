/**
 * ============================================================================
 * @file InputManager.cpp
 * @brief Implementation of the InputManager class for Encoders & Switches.
 * ============================================================================
 */

#include "InputManager.h"

// ----------------------------------------------------------------------------
// Pin Assignments from Master Hardware Pinout (HardwareSpecification.md)
// ----------------------------------------------------------------------------
// Rotary Encoder 1 (Time Knob)
#define ENC1_CLK_PIN 25  // Rotary Enc 1 CLK (Interrupt)
#define ENC1_DT_PIN  32  // Rotary Enc 1 DT
#define ENC1_SW_PIN  33  // Rotary Enc 1 Pushbutton Switch

// Rotary Encoder 2 (Menu Knob)
#define ENC2_CLK_PIN 4   // Rotary Enc 2 CLK (Interrupt)
#define ENC2_DT_PIN  13  // Rotary Enc 2 DT
#define ENC2_SW_PIN  23  // Rotary Enc 2 Pushbutton Switch

#define DEBOUNCE_DELAY_MS 40   // Debounce window for tactile pushbuttons
#define LONG_PRESS_MS     1500 // Hold duration (ms) for Encoder 2 long-press menu entry

//switch 1
#define SW1_PIN 34
#define SW2_PIN 35
#define SW3_PIN 39



// Spinlock protecting ISR/main-loop encoder state on ESP32
portMUX_TYPE InputManager::_encMux = portMUX_INITIALIZER_UNLOCKED;

// 16-entry Gray-code quadrature transition table stored in DRAM for IRAM ISR safety.
// Preserves original polarity: CW (11->01->00->10->11) = +4 -> +1 tick; CCW = -4 -> -1 tick.
DRAM_ATTR static const int8_t QEM_TABLE[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
};

// Static member variable definitions (Encoder 1)
volatile int InputManager::_encoder1Ticks = 0;
volatile uint8_t InputManager::_enc1State = 0;
volatile int8_t InputManager::_enc1Accum = 0;

// Static member variable definitions (Encoder 2)
volatile int InputManager::_encoder2Ticks = 0;
volatile uint8_t InputManager::_enc2State = 0;
volatile int8_t InputManager::_enc2Accum = 0;

/**
 * @brief Shared Gray-code quadrature decoder invoked from encoder ISRs.
 */
void IRAM_ATTR InputManager::decodeEncoder(uint8_t clkPin, uint8_t dtPin,
                                           volatile uint8_t& state,
                                           volatile int8_t& accum,
                                           volatile int& ticks) {
    uint8_t cur = ((uint8_t)digitalRead(clkPin) << 1) | (uint8_t)digitalRead(dtPin);

    portENTER_CRITICAL_ISR(&_encMux);
    int8_t step = QEM_TABLE[(state << 2) | cur];
    state = cur;
    if (step != 0) {
        accum += step;
        if (accum >= 4) {
            ticks++;
            accum -= 4;
        } else if (accum <= -4) {
            ticks--;
            accum += 4;
        }
    }
    portEXIT_CRITICAL_ISR(&_encMux);
}

/**
 * @brief Hardware Interrupt Service Routine for Encoder 1.
 */
void IRAM_ATTR InputManager::isrEncoder1() {
    decodeEncoder(ENC1_CLK_PIN, ENC1_DT_PIN, _enc1State, _enc1Accum, _encoder1Ticks);
}

/**
 * @brief Hardware Interrupt Service Routine for Encoder 2.
 */
void IRAM_ATTR InputManager::isrEncoder2() {
    decodeEncoder(ENC2_CLK_PIN, ENC2_DT_PIN, _enc2State, _enc2Accum, _encoder2Ticks);
}

static void initEncoderPins(uint8_t clkPin, uint8_t dtPin, uint8_t swPin,
                            void (*isr)(), volatile uint8_t& state,
                            volatile int8_t& accum) {
    pinMode(clkPin, INPUT_PULLUP);
    pinMode(dtPin,  INPUT_PULLUP);
    pinMode(swPin,  INPUT_PULLUP);

    state = ((uint8_t)digitalRead(clkPin) << 1) | (uint8_t)digitalRead(dtPin);
    accum = 0;
    attachInterrupt(digitalPinToInterrupt(clkPin), isr, CHANGE);
    attachInterrupt(digitalPinToInterrupt(dtPin),  isr, CHANGE);
}

static int consumeEncoderDelta(portMUX_TYPE& mux, volatile int& ticks, int& lastRead) {
    portENTER_CRITICAL(&mux);
    int currentTicks = ticks;
    int delta = currentTicks - lastRead;
    lastRead = currentTicks;
    portEXIT_CRITICAL(&mux);
    return delta;
}

InputManager::InputManager()
    : _lastReadTicks1(0),
      _lastReadTicks2(0),
      _btn1Pressed(false),
      _btn1LastReading(HIGH),
      _btn1LastDebounceTime(0),
      _btn1ClickEvent(false),
      _btn2Pressed(false),
      _btn2LastReading(HIGH),
      _btn2LastDebounceTime(0),
      _btn2ClickEvent(false),
      _btn2PressStartTime(0),
      _btn2LongPressTriggered(false),
      _btn2LongPressEvent(false),
      _sw1state(false),
      _sw2state(false),
      _sw3state(false) {}

void InputManager::init() {
    initEncoderPins(ENC1_CLK_PIN, ENC1_DT_PIN, ENC1_SW_PIN,
                    isrEncoder1, _enc1State, _enc1Accum);
    initEncoderPins(ENC2_CLK_PIN, ENC2_DT_PIN, ENC2_SW_PIN,
                    isrEncoder2, _enc2State, _enc2Accum);

    // --- Configure Switches --- ///
    pinMode(SW1_PIN, INPUT);
    pinMode(SW2_PIN, INPUT);
    pinMode(SW3_PIN, INPUT);

    _sw1state = digitalRead(SW1_PIN) == HIGH;
    _sw2state = digitalRead(SW2_PIN) == HIGH;
    _sw3state = digitalRead(SW3_PIN) == HIGH;

}

void InputManager::update() {
    uint32_t now = millis();

    // ------------------------------------------------------------------------
    // Pushbutton 1 Debounce State Machine (Encoder 1)
    // ------------------------------------------------------------------------
    bool reading1 = (digitalRead(ENC1_SW_PIN) == LOW); // true = pressed

    if (reading1 != _btn1LastReading) {
        _btn1LastDebounceTime = now;
        _btn1LastReading = reading1;
    }

    if ((now - _btn1LastDebounceTime) > DEBOUNCE_DELAY_MS) {
        if (reading1 && !_btn1Pressed) {
            _btn1ClickEvent = true;
        }
        _btn1Pressed = reading1;
    }

    // ------------------------------------------------------------------------
    // Pushbutton 2 Debounce State Machine (Encoder 2)
    // ------------------------------------------------------------------------
    bool reading2 = (digitalRead(ENC2_SW_PIN) == LOW); // true = pressed

    if (reading2 != _btn2LastReading) {
        _btn2LastDebounceTime = now;
        _btn2LastReading = reading2;
    }

    if ((now - _btn2LastDebounceTime) > DEBOUNCE_DELAY_MS) {
        if (reading2 && !_btn2Pressed) {
            _btn2PressStartTime = now;
            _btn2LongPressTriggered = false;
        } else if (reading2 && _btn2Pressed) {
            if (!_btn2LongPressTriggered && (now - _btn2PressStartTime >= LONG_PRESS_MS)) {
                _btn2LongPressEvent = true;
                _btn2LongPressTriggered = true;
            }
        } else if (!reading2 && _btn2Pressed) {
            if (!_btn2LongPressTriggered) {
                _btn2ClickEvent = true;
            }
        }
        _btn2Pressed = reading2;
    }
    // ------------------------------------------------------------------------
    // Swtiches state update
    // ------------------------------------------------------------------------
    _sw1state = digitalRead(SW1_PIN) == HIGH;
    _sw2state = digitalRead(SW2_PIN) == HIGH;
    _sw3state = digitalRead(SW3_PIN) == HIGH;


}

int InputManager::getEncoder1Delta() {
    return consumeEncoderDelta(_encMux, _encoder1Ticks, _lastReadTicks1);
}

bool InputManager::isButton1Clicked() {
    if (_btn1ClickEvent) {
        _btn1ClickEvent = false;
        return true;
    }
    return false;
}

int InputManager::getEncoder2Delta() {
    return consumeEncoderDelta(_encMux, _encoder2Ticks, _lastReadTicks2);
}

bool InputManager::isButton2Clicked() {
    if (_btn2ClickEvent) {
        _btn2ClickEvent = false;
        return true;
    }
    return false;
}

bool InputManager::isButton2LongPressed() {
    if (_btn2LongPressEvent) {
        _btn2LongPressEvent = false;
        return true;
    }
    return false;
}

bool InputManager::switchState(int switchNumber) {
    switch (switchNumber) {
        case 1:
            return _sw1state;
        case 2:
            return _sw2state;
        case 3:
            return _sw3state;
        default:
            return false; // Invalid switch number
    }
}

void InputManager::clearDeltas() {
    portENTER_CRITICAL(&_encMux);
    _lastReadTicks1 = _encoder1Ticks;
    _lastReadTicks2 = _encoder2Ticks;
    _enc1Accum = 0;
    _enc2Accum = 0;
    _btn1ClickEvent = false;
    _btn2ClickEvent = false;
    _btn2LongPressEvent = false;
    portEXIT_CRITICAL(&_encMux);
}


