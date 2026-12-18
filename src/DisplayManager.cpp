/**
 * ============================================================================
 * @file DisplayManager.cpp
 * @brief Implementation of the DisplayManager class for HT16K33 7-Segment.
 * ============================================================================
 */

#include "DisplayManager.h"

DisplayManager::DisplayManager()
    : _i2cAddress(0x70),
      _brightness(10), // default comfortable medium-high brightness
      _use24Hour(false),
      _initialized(false) {
}

bool DisplayManager::init(uint8_t address) {
    _i2cAddress = address;

    // Load saved display preferences from ESP32 NVS Flash
    _prefs.begin("disp_cfg", false);
    uint8_t savedBrightness = _prefs.getUChar("disp_b", 10);
    if (savedBrightness > 15) savedBrightness = 15;
    _brightness = savedBrightness;
    _use24Hour = _prefs.getBool("fmt_24h", false);
    _prefs.end();

    // Check if device responds on I2C bus
    Wire.beginTransmission(_i2cAddress);
    byte error = Wire.endTransmission();
    if (error != 0) {
        _initialized = false;
        return false;
    }

    _matrix.begin(_i2cAddress);
    _matrix.setBrightness(_brightness);
    _matrix.clear();
    _matrix.writeDisplay();
    _initialized = true;
    return true;
}

void DisplayManager::showTime(uint8_t hour, uint8_t minute, bool colon, bool leadingZero,
                              bool blinkHours, bool blinkMinutes, bool blinkOn, bool showPmDot) {
    if (!_initialized) return;

    // Digits 0-1: Hours (blank when blinking off)
    if (blinkHours && !blinkOn) {
        _matrix.writeDigitRaw(0, 0x00);
        _matrix.writeDigitRaw(1, 0x00);
    } else {
        if (hour < 10 && !leadingZero) {
            _matrix.writeDigitRaw(0, 0x00); // Blank leading zero
        } else {
            _matrix.writeDigitNum(0, (hour / 10) % 10);
        }
        _matrix.writeDigitNum(1, hour % 10);
    }

    // Digit 2: Center colon (0x02) + top-left PM indicator dot (0x04)
    uint8_t dotMask = (colon ? 0x02 : 0x00) | (showPmDot ? 0x04 : 0x00);
    _matrix.writeDigitRaw(2, dotMask);

    // Digits 3-4: Minutes (blank when blinking off)
    if (blinkMinutes && !blinkOn) {
        _matrix.writeDigitRaw(3, 0x00);
        _matrix.writeDigitRaw(4, 0x00);
    } else {
        _matrix.writeDigitNum(3, (minute / 10) % 10);
        _matrix.writeDigitNum(4, minute % 10);
    }

    _matrix.writeDisplay();
}

void DisplayManager::showLabeledValue(char prefix, int value) {
    if (!_initialized) return;

    uint8_t prefixMask = 0x00;
    switch (prefix) {
        case 'L': prefixMask = 0x38; break;
        case 'd': prefixMask = 0x5E; break;
        case 'A': prefixMask = 0x77; break;
        case 'C': prefixMask = 0x39; break;
        default:  prefixMask = 0x00; break;
    }

    if (value < 0) value = 0;
    if (value > 999) value = 999;

    _matrix.writeDigitRaw(0, prefixMask);
    if (value >= 100) {
        _matrix.writeDigitNum(1, (value / 100) % 10);
    } else {
        _matrix.writeDigitRaw(1, 0x00);
    }
    _matrix.writeDigitRaw(2, 0x00); // Colon off
    if (value >= 10) {
        _matrix.writeDigitNum(3, (value / 10) % 10);
    } else {
        _matrix.writeDigitRaw(3, 0x00);
    }
    _matrix.writeDigitNum(4, value % 10);
    _matrix.writeDisplay();
}

void DisplayManager::showFormatMode(bool use24Hour) {
    if (!_initialized) return;

    _matrix.writeDigitNum(0, use24Hour ? 2 : 1);
    _matrix.writeDigitNum(1, use24Hour ? 4 : 2);
    _matrix.writeDigitRaw(2, 0x00); // Colon off
    _matrix.writeDigitRaw(3, 0x00); // Blank gap
    _matrix.writeDigitRaw(4, 0x76); // 'H'
    _matrix.writeDisplay();
}

void DisplayManager::showNumber(int number, bool colon) {
    if (!_initialized) return;
    _matrix.print(number, DEC);
    _matrix.drawColon(colon);
    _matrix.writeDisplay();
}

void DisplayManager::setBrightness(uint8_t level) {
    if (level > 15) level = 15;
    _brightness = level;
    if (_initialized) {
        _matrix.setBrightness(_brightness);
        _matrix.writeDisplay();
    }
}

void DisplayManager::saveBrightnessToFlash() {
    _prefs.begin("disp_cfg", false);
    _prefs.putUChar("disp_b", _brightness);
    _prefs.end();
}

void DisplayManager::setUse24Hour(bool use24Hour) {
    _use24Hour = use24Hour;
    _prefs.begin("disp_cfg", false);
    _prefs.putBool("fmt_24h", _use24Hour);
    _prefs.end();
}

void DisplayManager::clear() {
    if (!_initialized) return;
    _matrix.clear();
    _matrix.writeDisplay();
}

