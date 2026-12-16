/** @file SSD1315.h
 *
 * Copyright (c) 2026 IACE
 */
#pragma once

#include <cstdint>
#include <initializer_list>
#include <ui/gfx.h>
#include "sys/i2c.h"

/**
 * 128x64 monochrome OLED with SSD1315 controller (SSD1306 command set) on I2C.
 *
 * Draw into the inherited UI::Canvas, then call flush() periodically. It
 * sends only the pages (8 rows) that changed since they were last sent, one
 * page per I2C request, the next one from the callback of the previous one,
 * so it never blocks and never floods the bus queue. A page whose transfer
 * failed is sent again after a timeout.
 *
 * \code
 * SSD1315 oled{i2c};
 * k.every(50, oled, &SSD1315::flush);
 * oled.text(0, 0, "Hallo");
 * \endcode
 */
class SSD1315 : public I2C::Device, public UI::Canvas {
public:
    /** configuration */
    struct Conf {
        uint8_t address = 0x3C;    ///< unshifted 7bit address (0x3D with SA0 high)
        bool flip = false;         ///< rotate by 180°
        bool internalIref = true;  ///< SSD1315 internal current reference (0xAD)
        uint8_t contrast = 0x7F;   ///< initial contrast
    };

    /** default configuration, see below */
    SSD1315(Sink<I2C::Request> &bus) : SSD1315(bus, Conf{}) { }
    /** send the init sequence and switch the display on */
    SSD1315(Sink<I2C::Request> &bus, Conf conf)
        : I2C::Device{bus, conf.address}, conf(conf) {
        init();
    }

    /** (re)send the init sequence, e.g. if the display was powered later */
    void init() {
        cmd({0xAE,             // display off
             0xD5, 0x80,       // clock divide / oscillator
             0xA8, 0x3F,       // multiplex 64
             0xD3, 0x00,       // display offset
             0x40,             // start line 0
             0x8D, 0x14,       // charge pump on
             0x20, 0x02,       // page addressing mode
             0xDA, 0x12,       // COM pins: alternative, no remap
             0xD9, 0xF1,       // pre-charge for internal charge pump
             0xDB, 0x20,       // VCOMH deselect level
             0xAD, uint8_t(conf.internalIref ? 0x30 : 0x00), // IREF
             0x2E,             // no scrolling
             0xA4,             // show RAM content
             0xA6});           // not inverted
        flip(conf.flip);
        contrast(conf.contrast);
        on(true);
        invalidate();
    }

    /** contrast / brightness 0..255 */
    void contrast(uint8_t c) { cmd({0x81, c}); }
    /** switch the panel on / off (sleep), RAM is kept */
    void on(bool on) { cmd({uint8_t(on ? 0xAF : 0xAE)}); }
    /** invert all pixels */
    void invert(bool inv) { cmd({uint8_t(inv ? 0xA7 : 0xA6)}); }
    /** rotate the picture by 180° */
    void flip(bool f) { cmd({uint8_t(f ? 0xA0 : 0xA1), uint8_t(f ? 0xC0 : 0xC8)}); }
    /** send all pages again with the next flush() */
    void invalidate() { sent = 0; }
    /** true while a page transfer is in flight */
    bool busy() const { return inflight >= 0; }

    /**
     * send changed pages, call periodically. Signature fits
     * `k.every(dt, oled, &SSD1315::flush)`.
     */
    void flush(uint32_t now, uint32_t = 0) {
        this->now = now;
        // the I2C driver drops failed requests without callback
        if (busy() && now - since > TIMEOUT_MS) inflight = -1;
        next();
    }

    void callback(const I2C::Request &rq) override {
        if (rq.mem != DATA || inflight < 0) return;
        hashes[inflight] = pending;
        sent |= 1 << inflight;
        inflight = -1;
        next();
    }

    static constexpr uint32_t TIMEOUT_MS = 100; ///< retry a page after this long
private:
    ///\cond false
    static constexpr uint8_t COMMAND = 0x00, DATA = 0x40;
    Conf conf;
    uint32_t hashes[8]{}, pending{}, now{}, since{};
    uint8_t sent{}, last{7};
    int8_t inflight = -1;

    void cmd(std::initializer_list<uint8_t> c) {
        bus.trypush({
            .dev = this,
            .data = Buffer<uint8_t>(c),
            .opts = {.read = false, .slave = false, .mem = true},
            .mem = COMMAND,
        });
    }
    static uint32_t hash(const uint8_t *p) {
        uint32_t h = 2166136261u; // FNV-1a
        for (int i = 0; i < W; ++i) h = (h ^ p[i]) * 16777619u;
        return h;
    }
    void next() {
        if (busy() || bus.full()) return;
        for (int i = 1; i <= 8; ++i) {
            // round robin, so a constantly changing page can't starve the others
            uint8_t p = (last + i) % 8;
            const uint8_t *page = buf + p * W;
            uint32_t h = hash(page);
            if (sent >> p & 1 && h == hashes[p]) continue;
            cmd({uint8_t(0xB0 | p), 0x00, 0x10}); // page p, column 0
            bus.trypush({
                .dev = this,
                .data = Buffer<uint8_t>(page, W),
                .opts = {.read = false, .slave = false, .mem = true},
                .mem = DATA,
            });
            inflight = p; last = p; pending = h; since = now;
            return;
        }
    }
    ///\endcond
};
