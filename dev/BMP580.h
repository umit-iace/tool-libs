/** @file BMP580.h
 *
 * Copyright (c) 2026 IACE
 */
#pragma once

#include "sys/i2c.h"
#include <cmath>

/**
 * Bosch BMP580/BMP581 barometric pressure and temperature sensor (I2C).
 *
 * Runs in normal mode at 5 Hz (pressure oversampling x16, temperature x2),
 * call measure() periodically to read the latest result without blocking.
 * As long as the chip id was not read (no answer, chip not powered yet)
 * measure() configures the sensor again.
 *
 * see https://www.bosch-sensortec.com/products/environmental-sensors/pressure-sensors/bmp581/
 */
struct BMP580 : I2C::Device {
    enum ADDR {
        DEFAULT = 0x46, ///< SDO to GND
        ALT = 0x47,     ///< SDO to VDDIO
    };
    enum REG : uint8_t {
        CHIP_ID = 0x01,
        TEMP_XLSB = 0x1d,   ///< temperature, then pressure, 3 bytes each
        OSR_CONFIG = 0x36,
        ODR_CONFIG = 0x37,
    };
    static constexpr uint8_t ID_580 = 0x50, ID_585 = 0x51;
    /// press_en, osr_p x16, osr_t x2
    static constexpr uint8_t OSR = 1 << 6 | 4 << 3 | 1;
    /// deep standby off, 5 Hz, normal mode
    static constexpr uint8_t ODR = 1 << 7 | 0x18 << 2 | 1;

    BMP580(Sink<I2C::Request> &bus, enum ADDR addr = DEFAULT) : I2C::Device{bus, addr} { configure(); }

    /** start async read of the latest result (configures the sensor until it answered) */
    void measure() {
        if (!ok()) return configure();
        bus.trypush({
            .dev = this,
            .data = Buffer<uint8_t>(6),
            .opts = {.read = true, .mem = true},
            .mem = TEMP_XLSB,
        });
    }

    void callback(const I2C::Request &rq) override {
        if (!rq.opts.read) return;
        if (rq.mem == CHIP_ID && rq.data.size == 1) {
            id = rq.data[0];
        } else if (rq.mem == TEMP_XLSB && rq.data.size == 6) {
            const auto *d = rq.data.buf;
            // 24 bit two's complement / 2^16 deg C, unsigned 24 bit / 2^6 Pa
            const int32_t t = int32_t(uint32_t(d[2]) << 24 | d[1] << 16 | d[0] << 8) >> 8;
            const uint32_t p = uint32_t(d[5]) << 16 | d[4] << 8 | d[3];
            temp = t / 65536.f;
            press = p / 64.f;
        }
    }

    /** chip id read and known */
    bool ok() const { return id == ID_580 || id == ID_585; }
    /** [deg C], NAN until the first result */
    float temperature() const { return temp; }
    /** [Pa] absolute, NAN until the first result */
    float pressure() const { return press; }

private:
    uint8_t id{};
    float temp = NAN, press = NAN;

    void writeReg(uint8_t reg, uint8_t val) {
        bus.trypush({.dev = this, .data = {val}, .opts = {.mem = true}, .mem = reg});
    }
    void configure() {
        writeReg(OSR_CONFIG, OSR);
        writeReg(ODR_CONFIG, ODR);
        bus.trypush({
            .dev = this,
            .data = Buffer<uint8_t>(1),
            .opts = {.read = true, .mem = true},
            .mem = CHIP_ID,
        });
    }
};
