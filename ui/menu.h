/** @file menu.h
 *
 * declarative hierarchical menu for a 128x64 display and a push-button knob
 *
 * Copyright (c) 2026 IACE
 */
#pragma once
#include <cmath>
#include <cstddef>
#include "gfx.h"
#include "input.h"

namespace UI {

/**
 * one menu entry. Don't fill it by hand, use the factories below
 * (Sub, Action, Int, Float, Enum, Bool, Value, Page). They are constexpr,
 * so `const UI::Item list[] = {...};` ends up in flash.
 */
struct Item {
    /** what the entry does */
    enum Kind : uint8_t {
        SUB,    ///< opens list (count Items)
        ACTION, ///< calls fn on click
        INT,    ///< edits int32_t *ptr in min..max by step
        FLOAT,  ///< edits float *ptr in min..max by step
        ENUM,   ///< edits uint8_t *ptr, one of count names in list
        BOOL,   ///< toggles bool *ptr on click
        VALUE,  ///< read-only live value from get()
        PAGE,   ///< full screen page drawn by draw()
    };
    const char *label;             ///< shown in the list
    Kind kind;
    uint8_t decimals = 0;          ///< INT, FLOAT, VALUE: decimals shown
    uint8_t count = 0;             ///< SUB: number of items, ENUM: number of names
    const char *unit = nullptr;    ///< INT, FLOAT, VALUE: unit shown after the value
    void *ptr = nullptr;           ///< edited variable
    const void *list = nullptr;    ///< SUB: const Item[], ENUM: const char *const[]
    float min = 0, max = 0, step = 1; ///< INT, FLOAT
    float (*get)() = nullptr;      ///< VALUE
    void (*fn)() = nullptr;        ///< ACTION, or called after an edit was confirmed
    void (*draw)(Canvas &) = nullptr; ///< PAGE: draws below the header (y >= 11)
};

/** submenu */
template<size_t N>
constexpr Item Sub(const char *label, const Item (&items)[N]) {
    return {.label = label, .kind = Item::SUB, .count = N, .list = items};
}
/** call fn on click */
constexpr Item Action(const char *label, void (*fn)()) {
    return {.label = label, .kind = Item::ACTION, .fn = fn};
}
/** integer parameter, changed() is called after the value was confirmed */
constexpr Item Int(const char *label, int32_t &v, int32_t min, int32_t max,
        int32_t step = 1, const char *unit = nullptr, void (*changed)() = nullptr) {
    return {.label = label, .kind = Item::INT, .unit = unit, .ptr = &v,
        .min = (float)min, .max = (float)max, .step = (float)step, .fn = changed};
}
/** float parameter, changed() is called after the value was confirmed */
constexpr Item Float(const char *label, float &v, float min, float max, float step,
        uint8_t decimals = 2, const char *unit = nullptr, void (*changed)() = nullptr) {
    return {.label = label, .kind = Item::FLOAT, .decimals = decimals, .unit = unit,
        .ptr = &v, .min = min, .max = max, .step = step, .fn = changed};
}
/** choice of one of names, v is the index */
template<size_t N>
constexpr Item Enum(const char *label, uint8_t &v, const char *const (&names)[N],
        void (*changed)() = nullptr) {
    return {.label = label, .kind = Item::ENUM, .count = N, .ptr = &v, .list = names,
        .fn = changed};
}
/** on/off switch, toggled by a click */
constexpr Item Bool(const char *label, bool &v, void (*changed)() = nullptr) {
    return {.label = label, .kind = Item::BOOL, .ptr = &v, .fn = changed};
}
/** read-only live value */
constexpr Item Value(const char *label, float (*get)(), uint8_t decimals = 1,
        const char *unit = nullptr) {
    return {.label = label, .kind = Item::VALUE, .decimals = decimals, .unit = unit,
        .get = get};
}
/** status / info page with custom drawing, click or long press returns */
constexpr Item Page(const char *label, void (*draw)(Canvas &)) {
    return {.label = label, .kind = Item::PAGE, .draw = draw};
}

/**
 * hierarchical menu driven by a Knob and rendered into a Canvas.
 *
 * - list: turn moves the selection bar, click opens / edits / toggles /
 *   triggers the selected item, long press goes back one level
 * - edit (INT, FLOAT, ENUM): turn changes the value (faster when turned
 *   fast), click confirms, long press cancels
 * - page: click or long press goes back
 *
 * after Conf::dimMs without input power() becomes DIM, after Conf::offMs SLEEP.
 * the input that wakes it up is swallowed.
 *
 * \code
 * int32_t setpoint = 100; float kp = 1.5; uint8_t mode; bool pump;
 * const char *const modes[] = {"Aus", "Manuell", "Regelung"};
 * float height() { return sensor.get(); }
 * void drawStatus(UI::Canvas &c) { c.text(0, 16, "IP 10.0.0.2"); }
 *
 * const UI::Item params[] = {
 *     UI::Int("Sollwert", setpoint, 0, 300, 5, "mm"),
 *     UI::Float("Kp", kp, 0, 10, 0.1, 1),
 *     UI::Bool("Pumpe", pump),
 * };
 * const UI::Item root[] = {
 *     UI::Enum("Modus", mode, modes),
 *     UI::Value("Höhe", height, 1, "mm"),
 *     UI::Sub("Parameter", params),
 *     UI::Action("Nullen", [] { enc.zero(); }),
 *     UI::Page("Status", drawStatus),
 * };
 * UI::Menu menu{"Ball-in-Tube", root};
 * \endcode
 *
 * Wiring it up with a Knob (see input.h) and an SSD1315, which is itself the Canvas:
 * \code
 * void hmi(uint32_t now, uint32_t) {
 *     bool detent = HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_6) && HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_7);
 *     knob.update(enc, !btn.get(), now, detent);
 *     menu.input(knob, now);
 *     static auto shown = UI::Menu::AWAKE;
 *     if (menu.power() != shown) {
 *         shown = menu.power();
 *         oled.contrast(shown == UI::Menu::DIM ? 0x08 : 0x7f);
 *         oled.on(shown != UI::Menu::SLEEP);
 *     }
 *     menu.render(oled);
 *     oled.flush(now);    // sends only changed pages, non-blocking
 * }
 *
 * int main() {
 *     menu.icons = [] { return uint8_t(wifiUp | (e.state == Experiment::RUN) << 2); };
 *     k.every(20, hmi);
 *     k.run();
 * }
 * \endcode
 */
class Menu {
public:
    /** configuration */
    struct Conf {
        uint32_t dimMs = 30000;  ///< DIM after this long without input, 0: never
        uint32_t offMs = 300000; ///< SLEEP after this long without input, 0: never
        uint16_t accelMs = 60;   ///< edit steps closer than this accelerate
        uint8_t accelMax = 10;   ///< largest multiplier of the step size
    };
    /** display power state requested by the menu */
    enum Power : uint8_t { AWAKE, DIM, SLEEP };
    /** visible list rows */
    static constexpr int ROWS = 5;

    /** menu with title and top level items */
    template<size_t N>
    Menu(const char *title, const Item (&root)[N], Conf conf = {})
        : conf(conf), stack{{title, root, uint8_t(N), 0, 0}} {
        static_assert(N > 0 && N < 256);
    }

    /**
     * feed knob input, call periodically (also without input, for the
     * screen timeout)
     */
    void input(int steps, Knob::Event ev, uint32_t now) {
        if (!steps && ev == Knob::NONE) {
            uint32_t idle = now - lastInput;
            if (conf.offMs && idle >= conf.offMs) pwr = SLEEP;
            else if (conf.dimMs && idle >= conf.dimMs) pwr = DIM;
            return;
        }
        lastInput = now;
        if (pwr != AWAKE) { pwr = AWAKE; return; }
        Frame &f = stack[depth];
        const Item &it = selected();
        switch (mode) {
        case LIST:
            if (steps) select(f.sel + steps);
            if (ev == Knob::LONG) back();
            if (ev == Knob::CLICK) open(selected());
            break;
        case EDIT:
            if (steps) turn(it, steps, now);
            if (ev == Knob::CLICK) { write(it); mode = LIST; if (it.fn) it.fn(); }
            if (ev == Knob::LONG) mode = LIST;
            break;
        case PAGE:
            if (ev != Knob::NONE) mode = LIST;
            break;
        }
    }
    /** convenience: take steps and event from a Knob */
    void input(Knob &knob, uint32_t now) { input(knob.steps(), knob.event(), now); }

    /** clear c and draw the current screen into it */
    void render(Canvas &c) const {
        c.clear();
        const Frame &f = stack[depth];
        const Item &it = f.items[f.sel];
        header(c, mode == LIST ? f.title : it.label);
        if (mode == PAGE) { if (it.draw) it.draw(c); return; }
        if (mode == EDIT) return renderEdit(c, it);
        for (int r = 0; r < ROWS && f.top + r < f.n; ++r) {
            int y = 11 + 10 * r;
            bool sel = f.top + r == f.sel;
            if (sel) c.fill(0, y - 1, 124, 10);
            row(c, f.items[f.top + r], y, sel ? OFF : ON);
        }
        if (f.n > ROWS) { // scroll indicator
            for (int y = 11; y < 61; y += 2) c.pixel(126, y);
            int h = 50 * ROWS / f.n;
            c.fill(125, 11 + (50 - h) * f.top / (f.n - ROWS), 3, h);
        }
    }

    /** back to the top level list */
    void home() { depth = 0; stack[0].sel = stack[0].top = 0; mode = LIST; }
    /** go back one level (cancels edits, closes pages) */
    void back() {
        if (mode != LIST) mode = LIST;
        else if (depth) --depth;
    }
    /** requested display power, map it to e.g. SSD1315::contrast() / on() */
    Power power() const { return pwr; }
    /** the item under the selection bar */
    const Item &selected() const { return stack[depth].items[stack[depth].sel]; }
    /** true while a value is being edited */
    bool editing() const { return mode == EDIT; }

    /**
     * status icons in the header: bit n set shows Icon::ALL[n],
     * e.g. `menu.icons = [] { return uint8_t(wifiUp << 0 | running << 2); };`
     */
    uint8_t (*icons)() = nullptr;
    Conf conf; ///< configuration, may be changed at runtime

private:
    ///\cond false
    static constexpr int DEPTH = 6;
    struct Frame {
        const char *title;
        const Item *items;
        uint8_t n, sel, top;
    } stack[DEPTH];
    uint8_t depth{};
    enum : uint8_t { LIST, EDIT, PAGE } mode{};
    Power pwr{};
    float edit{};
    uint32_t lastInput{}, lastTurn{};
    uint8_t streak{};

    void select(int s) {
        Frame &f = stack[depth];
        f.sel = s < 0 ? 0 : s >= f.n ? f.n - 1 : s;
        if (f.sel < f.top) f.top = f.sel;
        if (f.sel >= f.top + ROWS) f.top = f.sel - ROWS + 1;
    }
    void open(const Item &it) {
        switch (it.kind) {
        case Item::SUB:
            if (depth + 1 < DEPTH && it.count) {
                stack[++depth] = {it.label, static_cast<const Item *>(it.list), it.count, 0, 0};
            }
            break;
        case Item::ACTION: if (it.fn) it.fn(); break;
        case Item::BOOL:
            *static_cast<bool *>(it.ptr) ^= true;
            if (it.fn) it.fn();
            break;
        case Item::INT: edit = *static_cast<int32_t *>(it.ptr); mode = EDIT; streak = 0; break;
        case Item::FLOAT: edit = *static_cast<float *>(it.ptr); mode = EDIT; streak = 0; break;
        case Item::ENUM: edit = *static_cast<uint8_t *>(it.ptr); mode = EDIT; break;
        case Item::PAGE: mode = PAGE; break;
        case Item::VALUE: break;
        }
    }
    void turn(const Item &it, int steps, uint32_t now) {
        if (it.kind == Item::ENUM) {
            int v = ((int)edit + steps) % it.count;
            edit = v < 0 ? v + it.count : v;
            return;
        }
        streak = now - lastTurn < conf.accelMs ? streak + 1 : 0;
        lastTurn = now;
        int mult = 1 + streak / 2;
        if (mult > conf.accelMax) mult = conf.accelMax;
        edit += steps * mult * it.step;
        if (edit < it.min) edit = it.min;
        if (edit > it.max) edit = it.max;
    }
    void write(const Item &it) const {
        switch (it.kind) {
        case Item::INT: *static_cast<int32_t *>(it.ptr) = lroundf(edit); break;
        case Item::FLOAT: *static_cast<float *>(it.ptr) = edit; break;
        case Item::ENUM: *static_cast<uint8_t *>(it.ptr) = edit; break;
        default: break;
        }
    }
    /** value of it as text, edit value while editing */
    const char *value(const Item &it, float v, char *buf) const {
        switch (it.kind) {
        case Item::ENUM: {
            uint8_t i = v;
            return i < it.count ? static_cast<const char *const *>(it.list)[i] : "?";
        }
        case Item::INT: case Item::FLOAT: case Item::VALUE:
            return fmt(buf, v, it.decimals);
        default: return "";
        }
    }
    float current(const Item &it) const {
        switch (it.kind) {
        case Item::INT: return *static_cast<int32_t *>(it.ptr);
        case Item::FLOAT: return *static_cast<float *>(it.ptr);
        case Item::ENUM: return *static_cast<uint8_t *>(it.ptr);
        case Item::VALUE: return it.get ? it.get() : NAN;
        default: return 0;
        }
    }
    void header(Canvas &c, const char *title) const {
        int x = Canvas::W;
        uint8_t mask = icons ? icons() : 0;
        for (int i = 0; i < 4; ++i) {
            if (mask >> i & 1) { x -= 9; c.bitmap(x, 0, Icon::ALL[i], 7); }
        }
        c.text(0, 0, title, ON, 1, x - 2);
        c.hline(0, 9, Canvas::W);
    }
    void row(Canvas &c, const Item &it, int y, Color col) const {
        char buf[16];
        int xr = 122;
        if (it.kind == Item::SUB || it.kind == Item::PAGE) {
            c.text(xr - 5, y, ">", col);
            xr -= 6;
        } else if (it.kind == Item::BOOL) {
            c.rect(xr - 7, y, 7, 7, col);
            if (*static_cast<bool *>(it.ptr)) c.fill(xr - 5, y + 2, 3, 3, col);
            xr -= 7;
        } else if (it.kind != Item::ACTION) {
            if (it.unit) {
                xr -= Canvas::textWidth(it.unit);
                c.text(xr, y, it.unit, col);
                xr -= 4; // wider than the 1px glyph gap, also in the inverted row
            }
            const char *v = value(it, current(it), buf);
            xr -= Canvas::textWidth(v);
            c.text(xr, y, v, col);
        }
        c.text(2, y, it.label, col, 1, xr - 3);
    }
    void renderEdit(Canvas &c, const Item &it) const {
        char buf[16];
        const char *v = value(it, edit, buf);
        int scale = Canvas::textWidth(v, 2) <= Canvas::W ? 2 : 1;
        int w = Canvas::textWidth(v, scale);
        int uw = it.unit ? Canvas::textWidth(it.unit) + 3 : 0;
        int x = (Canvas::W - w - uw) / 2;
        x = c.text(x < 0 ? 0 : x, 22, v, ON, scale);
        if (it.unit) c.text(x + 2, 22 + 7 * scale - 7, it.unit);
        if (it.kind != Item::ENUM && it.max > it.min) {
            c.bar(4, 50, Canvas::W - 8, 8, (edit - it.min) / (it.max - it.min));
        }
    }
    ///\endcond
};
}
