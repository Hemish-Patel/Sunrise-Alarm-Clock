#pragma once

#include <Arduino.h>

/**
 * ============================================================================
 * @file LightController.h
 * @brief Subsystem Manager for 50Hz AC Phase-Angle TRIAC Dimming (RobotDyn).
 *
 * Part of the ESP32 Sunrise Alarm Clock Project.
 *
 * Runs hardware interrupts on Core 1 using dedicated Timer 1 (leaving Timer 0
 * for 20kHz birdsong DAC audio and Core 0 free for future Wi-Fi / Bluetooth).
 * ============================================================================
 */
class LightController {
public:
    // UK 50Hz Mains Phase-Angle Constants (microseconds)
    static const uint32_t HALF_CYCLE_US  = 10000; // 50Hz AC half-cycle (100 crossings/sec)
    static const uint32_t ZC_BLANKING_US = 7500;  // Glitch blanking window (caps noise rate <= 133Hz)
    static const uint32_t MIN_DELAY_US   = 600;   // 100% brightness delay (full bright firing angle)
    static const uint32_t MAX_DELAY_US   = 8300;  // 1% brightness delay (lowest stable LED dim angle)
    static const uint32_t GATE_PULSE_US  = 40;    // 40us trigger pulse for MOC3021 optocoupler

    LightController();

    /**
     * @brief Configure Z-C input, TRIAC gate output, and dedicated Timer 1 on Core 1.
     * @param zcPin Zero-cross detector pin (Default: GPIO 36, external pull-up on dimmer).
     * @param gatePin Optocoupler TRIAC gate trigger pin (Default: GPIO 26).
     */
    void init(uint8_t zcPin = 36, uint8_t gatePin = 26);

    /**
     * @brief Set lamp brightness from 0% (OFF) to 100% (Full ON).
     * @param percent Target brightness [0 - 100].
     */
    void setBrightness(uint8_t percent);

    /**
     * @brief Immediately turn the lamp off (0%).
     */
    void turnOff() { setBrightness(0); }

    /** @brief Return current configured lamp brightness [0 - 100%]. */
    uint8_t getBrightness() const { return _brightness; }

    /**
     * @brief Returns true if a valid 50Hz zero-cross pulse was detected within the last 250ms.
     */
    bool isMainsDetected() const;

    /** @brief Return cumulative count of validated zero-crossings since init(). */
    uint32_t getZeroCrossCount() const;

private:
    uint8_t _zcPin;
    uint8_t _gatePin;
    uint8_t _brightness;
    bool _initialized;

    static void IRAM_ATTR isrZeroCross();
    static void IRAM_ATTR isrDimmerTimer();
};
