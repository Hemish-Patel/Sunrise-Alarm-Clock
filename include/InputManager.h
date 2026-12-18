#pragma once

#include <Arduino.h>

/**
 * ============================================================================
 * @file InputManager.h
 * @brief Subsystem Manager for Rotary Encoders and Toggle Switches.
 * 
 * Part of the ESP32 Sunrise Alarm Clock Project.
 * 
 * Features:
 *  - Hardware-interrupt-driven quadrature encoder decoding (zero missed steps).
 *  - Software debouncing for encoder pushbuttons.
 *  - Event-driven consumption (returns delta and resets for state machines).
 * ============================================================================
 */
class InputManager {
public:
    InputManager();

    /**
     * @brief Configure GPIOs, internal pull-ups, and attach hardware interrupts.
     */
    void init();

    /**
     * @brief Periodic polling method for button debouncing. Call regularly in loop().
     */
    void update();

    /**
     * @brief Flushes any accumulated rotation ticks and button events on all encoders.
     * Call when transitioning between state machine states to prevent input bleeding.
     */
    void clearDeltas();

    // ========================================================================
    // ROTARY ENCODER 1 (Time Knob: GPIO 25 CLK, GPIO 32 DT, GPIO 33 SW)
    // ========================================================================

    /**
     * @brief Get the accumulated rotation step delta for Encoder 1 since last read.
     * @return Positive for Clockwise (+1, +2...), Negative for Counter-Clockwise (-1, -2...), or 0.
     */
    int getEncoder1Delta();

    /**
     * @brief Checks if Encoder 1 button was clicked (pressed and released).
     * @return true once per click event.
     */
    bool isButton1Clicked();

    /**
     * @brief Checks if Encoder 1 button is currently being held down.
     */
    bool isButton1Down() const { return _btn1Pressed; }

    // ========================================================================
    // ROTARY ENCODER 2 (Menu Knob: GPIO 4 CLK, GPIO 13 DT, GPIO 23 SW)
    // ========================================================================

    /**
     * @brief Get the accumulated rotation step delta for Encoder 2 since last read.
     * @return Positive for Clockwise (+1, +2...), Negative for Counter-Clockwise (-1, -2...), or 0.
     */
    int getEncoder2Delta();

    /**
     * @brief Checks if Encoder 2 button was short-clicked (released before long-press threshold).
     * @return true once per short-click event.
     */
    bool isButton2Clicked();

    /**
     * @brief Checks if Encoder 2 button was held down for the long-press threshold (1.5s).
     * @return true once when the long-press triggers.
     */
    bool isButton2LongPressed();

    /**
     * @brief Checks if Encoder 2 button is currently being held down.
     */
    bool isButton2Down() const { return _btn2Pressed; }

    /**
     * @brief Checks the state of a switch.
     * @param switchNumber The switch number (1, 2, or 3).
     * @return true if the switch is on, false otherwise.
     */
    bool switchState(int switchNumber);

    // Semantic helpers matching physical hardware switch mapping
    bool isLightArmed() { return switchState(1); } // Switch 1: Light Arm (GPIO 34)
    bool isAudioArmed() { return switchState(2); } // Switch 2: Audio Arm (GPIO 35)
    bool isBellArmed()  { return switchState(3); } // Switch 3: Bell Arm  (GPIO 39)

private:
    // Static Interrupt Service Routines (ISRs stored in IRAM on ESP32)
    static void IRAM_ATTR isrEncoder1();
    static void IRAM_ATTR isrEncoder2();
    static void IRAM_ATTR decodeEncoder(uint8_t clkPin, uint8_t dtPin,
                                        volatile uint8_t& state,
                                        volatile int8_t& accum,
                                        volatile int& ticks);

    // Volatile state variables accessed inside ISRs
    static portMUX_TYPE _encMux;

    static volatile int _encoder1Ticks;
    static volatile uint8_t _enc1State;
    static volatile int8_t _enc1Accum;

    static volatile int _encoder2Ticks;
    static volatile uint8_t _enc2State;
    static volatile int8_t _enc2Accum;

    // Local tracking for consumed deltas
    int _lastReadTicks1;
    int _lastReadTicks2;

    // Pushbutton debouncing state (Encoder 1)
    bool _btn1Pressed;
    bool _btn1LastReading;
    uint32_t _btn1LastDebounceTime;
    bool _btn1ClickEvent;

    // Pushbutton debouncing state (Encoder 2)
    bool _btn2Pressed;
    bool _btn2LastReading;
    uint32_t _btn2LastDebounceTime;
    bool _btn2ClickEvent;
    uint32_t _btn2PressStartTime;
    bool _btn2LongPressTriggered;
    bool _btn2LongPressEvent;

    //Swithches 
    bool _sw1state;
    bool _sw2state;
    bool _sw3state;
};
