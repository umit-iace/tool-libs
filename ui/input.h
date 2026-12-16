/** @file input.h
 *
 * push-button rotary encoder ("knob") input, hardware independent
 *
 * Copyright (c) 2026 IACE
 */
#pragma once
#include <cstdint>

namespace UI {

/**
 * turns the raw counter of a quadrature encoder and the level of its
 * push button into detent steps and debounced click / long press events.
 *
 * Feed it periodically (e.g. every 10ms) from the main loop. Without
 * external pull-ups / RC filter enable the internal pull-ups and the
 * timer input filter:
 * \code
 * TIMER::Encoder enc{{.tim = TIM3,
 *     .a = AFIO{GPIO_PIN_6, GPIOC, GPIO_AF2_TIM3, GPIO_PULLUP},
 *     .b = AFIO{GPIO_PIN_7, GPIOC, GPIO_AF2_TIM3, GPIO_PULLUP},
 *     .filter = 0xf}};
 * DIO btn{GPIO_PIN_5, GPIOB, GPIO_MODE_INPUT, GPIO_PULLUP};
 * UI::Knob knob;
 * // button pulls to GND; A and B are both high at a detent
 * bool detent = HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_6) && HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_7);
 * knob.update(enc, !btn.get(), now, detent);
 * \endcode
 *
 * The timer encoder mode (TIM_ENCODERMODE_TI12) counts all 4 edges of a
 * quadrature cycle. Same Sky ACZ11BR1E-15FA1-20C: 20 ppr with 20 detents,
 * i.e. one full cycle and 4 counts per detent (the default), chatter up to
 * 5ms. 15 ppr / 30 detent models (ACZ11...-30C15P) need 2.
 */
class Knob {
public:
    /** button events */
    enum Event : uint8_t {
        NONE,  ///< nothing happened
        CLICK, ///< released before Conf::longMs
        LONG,  ///< held for Conf::longMs, fired while still held
    };
    /** configuration */
    struct Conf {
        uint8_t countsPerDetent = 4; ///< encoder counts per detent click
        uint16_t debounceMs = 10;    ///< button level must be stable this long
        uint16_t longMs = 600;       ///< hold time for a LONG press
        bool reverse = false;        ///< swap the turning direction
    };
    /** construct with default configuration */
    Knob() : conf{} { }
    /** construct with configuration */
    Knob(Conf conf) : conf(conf) { }

    /**
     * update with the raw (wrapping) encoder counter, the button level
     * (true = pressed) and the current time in ms.
     *
     * detent: the encoder rests in a detent right now (e.g. A and B both
     * high). Optional, re-aligns the step detection with the detents if the
     * counter was not started in one or lost counts.
     */
    void update(int16_t count, bool pressed, uint32_t now, bool detent = false) {
        if (!started) { last = count; started = true; }
        acc += (int16_t)(count - last);
        last = count;
        // truncating keeps the remainder, so bouncing around a detent never steps
        int s = acc / conf.countsPerDetent;
        acc -= s * conf.countsPerDetent;
        if (detent && acc) { // misaligned: the nearer detent wins
            if (2 * acc >= conf.countsPerDetent) ++s;
            if (-2 * acc >= conf.countsPerDetent) --s;
            acc = 0;
        }
        pending += conf.reverse ? -s : s;

        if (pressed != raw) { raw = pressed; since = now; }
        else if (raw != down && now - since >= conf.debounceMs) {
            down = raw;
            if (down) { downAt = now; longFired = false; }
            else if (!longFired) ev = CLICK;
        }
        if (down && !longFired && now - downAt >= conf.longMs) {
            longFired = true;
            ev = LONG;
        }
    }
    /**
     * update from an encoder with `measure()` and `getValue()`,
     * e.g. TIMER::Encoder from sys/encoder.h
     */
    template<typename Enc>
    void update(Enc &enc, bool pressed, uint32_t now, bool detent = false) {
        enc.measure();
        update((int16_t)enc.getValue(), pressed, now, detent);
    }
    /** detent steps since the last call, positive clockwise */
    int steps() { int s = pending; pending = 0; return s; }
    /** button event since the last call */
    Event event() { Event e = ev; ev = NONE; return e; }
    /** debounced button state */
    bool held() const { return down; }

    Conf conf; ///< configuration, may be changed at runtime
private:
    ///\cond false
    bool started{}, raw{}, down{}, longFired{};
    int16_t last{};
    int acc{}, pending{};
    uint32_t since{}, downAt{};
    Event ev{};
    ///\endcond
};
}
