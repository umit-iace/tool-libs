#include <doctest/doctest.h>
#include <cstring>
#include <string>
#include <vector>
#include <ui/menu.h>
#include <dev/SSD1315.h>

using UI::Knob;

TEST_CASE("tool-libs: hmi: knob steps") {
    Knob kn; // 4 counts per detent
    kn.update(1000, false, 0); // first sample only sets the origin
    CHECK(kn.steps() == 0);
    kn.update(1003, false, 1);
    CHECK(kn.steps() == 0);
    kn.update(1004, false, 2);
    CHECK(kn.steps() == 1);
    // bouncing around the detent does not step
    for (int16_t c : {1003, 1005, 1003, 1004}) kn.update(c, false, 3);
    CHECK(kn.steps() == 0);
    kn.update(1004 - 8, false, 4);
    CHECK(kn.steps() == -2);
    // counter wraps around
    Knob w{{.countsPerDetent = 2, .reverse = true}};
    w.update(32766, false, 0);
    w.update(-32766, false, 1); // +4 counts across the wrap
    CHECK(w.steps() == -2);
    // started between detents (offset 2): detent sync re-aligns
    Knob s;
    s.update(2, false, 0);
    s.update(5, false, 1, true); // +3, rests in the next detent
    CHECK(s.steps() == 1);
    s.update(1, false, 2, true); // -4, previous detent
    CHECK(s.steps() == -1);
    s.update(6, false, 3);       // +5 without sync: one step, remainder 1
    CHECK(s.steps() == 1);
    s.update(6, false, 4, true); // in a detent: remainder dropped, no step
    CHECK(s.steps() == 0);
    s.update(2, false, 5, true);
    CHECK(s.steps() == -1);
}

TEST_CASE("tool-libs: hmi: knob button") {
    Knob kn;
    auto feed = [&](bool p, uint32_t from, uint32_t to) {
        for (uint32_t t = from; t < to; t += 5) kn.update(0, p, t);
    };
    // short bounce is ignored
    feed(true, 0, 5);
    feed(false, 5, 50);
    CHECK(kn.event() == Knob::NONE);
    // click on release
    feed(true, 50, 200);
    CHECK(kn.held());
    CHECK(kn.event() == Knob::NONE);
    feed(false, 200, 250);
    CHECK(kn.event() == Knob::CLICK);
    CHECK(kn.event() == Knob::NONE);
    // long press fires while held, release adds nothing
    feed(true, 300, 1000);
    CHECK(kn.event() == Knob::LONG);
    feed(false, 1000, 1100);
    CHECK(kn.event() == Knob::NONE);
}

TEST_CASE("tool-libs: hmi: fmt") {
    char b[16];
    CHECK(strcmp(UI::fmt(b, 1.15f, 2), "1.15") == 0);
    CHECK(strcmp(UI::fmt(b, -0.5f, 1), "-0.5") == 0);
    CHECK(strcmp(UI::fmt(b, -0.04f, 1), "0.0") == 0);
    CHECK(strcmp(UI::fmt(b, 300, 0), "300") == 0);
    CHECK(strcmp(UI::fmt(b, 2.05f, 3), "2.050") == 0);
}

TEST_CASE("tool-libs: hmi: canvas text") {
    UI::Canvas c;
    int x = c.text(10, 3, "A");
    CHECK(x == 16);
    // 'A' = 7E 11 11 11 7E, shifted down 3 rows into pages 0 and 1
    CHECK(c.buf[10] == uint8_t(0x7E << 3));
    CHECK(c.buf[128 + 10] == (0x7E >> 5));
    CHECK(c.buf[11] == uint8_t(0x11 << 3));
    CHECK(!c.get(15, 3));
    CHECK(UI::Canvas::textWidth("AB") == 11);
    CHECK(UI::Canvas::textWidth("°C") == 11); // UTF-8 degree is one glyph
    CHECK(UI::Canvas::textWidth("12", 2) == 22);
    // inverted text
    c.clear();
    c.fill(0, 0, 20, 8);
    c.text(1, 0, "|", UI::OFF);
    CHECK(c.buf[0] == 0xff);
    CHECK(c.buf[3] == 0x80); // '|' cleared rows 0..6 of column 1+2
    // clipping
    c.pixel(-1, 0); c.pixel(128, 70);
    c.clear();
    c.text(120, 0, "AB");
    CHECK(c.get(120, 1));
    CHECK(!c.get(126, 1));
}

int32_t setpoint = 100;
float kp = 1.5f;
uint8_t mode = 0;
bool pump = false;
int actions = 0, changes = 0;
const char *const modes[] = {"Aus", "Manuell", "Regelung"};
float height() { return 42.25f; }
void drawStatus(UI::Canvas &c) { c.text(0, 20, "status"); }

constexpr UI::Item params[] = {
    UI::Int("Sollwert", setpoint, 0, 300, 5, "mm", [] { ++changes; }),
    UI::Float("Kp", kp, 0, 10, 0.1f, 1),
    UI::Bool("Pumpe", pump),
};
constexpr UI::Item root[] = {
    UI::Enum("Modus", mode, modes),
    UI::Value("Höhe", height, 1, "mm"),
    UI::Sub("Parameter", params),
    UI::Action("Nullen", [] { ++actions; }),
    UI::Page("Status", drawStatus),
    UI::Action("A6", nullptr),
    UI::Action("A7", nullptr),
};

// is ASCII s drawn anywhere in row y (inv: as inverted text)?
static bool shows(const UI::Canvas &c, int y, const char *s, bool inv = false, int sc = 1) {
    int n = strlen(s);
    for (int x = 0; x + (6 * n - 1) * sc <= 128; ++x) {
        bool ok = true;
        for (int k = 0; k < n && ok; ++k)
            for (int i = 0; i < 5 && ok; ++i)
                for (int j = 0; j < 7 && ok; ++j)
                    ok = (c.get(x + (6 * k + i) * sc, y + j * sc) != inv)
                        == bool(UI::FONT[s[k] - 32][i] >> j & 1);
        if (ok) return true;
    }
    return false;
}

TEST_CASE("tool-libs: hmi: menu") {
    UI::Menu m{"Rig", root, {.dimMs = 1000, .offMs = 2000}};
    UI::Canvas c;
    uint32_t t = 0;
    auto in = [&](int steps, Knob::Event ev = Knob::NONE) { m.input(steps, ev, t += 100); };

    m.render(c);
    CHECK(shows(c, 11, "Modus", true)); // selected row is inverted
    CHECK(shows(c, 21, "42.3"));
    CHECK(shows(c, 21, "mm"));
    CHECK(shows(c, 0, "Rig"));
    CHECK(c.get(126, 11)); // scroll indicator: 7 items > 5 rows

    SUBCASE("enum edit wraps, long press cancels") {
        in(0, Knob::CLICK);
        CHECK(m.editing());
        in(-1);
        in(0, Knob::CLICK);
        CHECK(mode == 2);
        in(0, Knob::CLICK);
        in(1);
        in(0, Knob::LONG);
        CHECK(!m.editing());
        CHECK(mode == 2);
        mode = 0;
    }
    SUBCASE("submenu, int edit with clamp, bool, back") {
        in(2);
        in(0, Knob::CLICK);
        CHECK(m.selected().label == std::string("Sollwert"));
        m.render(c);
        CHECK(shows(c, 0, "Parameter"));
        in(0, Knob::CLICK);
        in(3);
        m.render(c);
        CHECK(shows(c, 0, "Sollwert"));
        CHECK(shows(c, 22, "115", false, 2)); // big digits
        CHECK(shows(c, 29, "mm"));
        in(0, Knob::CLICK);
        CHECK(setpoint == 115);
        CHECK(changes == 1);
        in(0, Knob::CLICK);
        in(-1000);
        in(0, Knob::CLICK);
        CHECK(setpoint == 0);
        in(2);
        in(0, Knob::CLICK);
        CHECK(pump);
        in(0, Knob::LONG);
        CHECK(m.selected().label == std::string("Parameter"));
        setpoint = 100; pump = false;
    }
    SUBCASE("acceleration on fast turns") {
        in(2); in(0, Knob::CLICK); in(1); in(0, Knob::CLICK); // Kp
        for (int i = 0; i < 10; ++i) m.input(1, Knob::NONE, t += 10);
        in(0, Knob::CLICK);
        CHECK(kp > 1.5f + 10 * 0.1f + 0.05f);
        kp = 1.5f;
    }
    SUBCASE("action, page, scrolling") {
        in(3); in(0, Knob::CLICK);
        CHECK(actions == 1);
        in(1); in(0, Knob::CLICK);
        m.render(c);
        CHECK(shows(c, 20, "status"));
        in(0, Knob::CLICK);
        in(10);
        CHECK(m.selected().label == std::string("A7"));
        m.render(c);
        CHECK(shows(c, 51, "A7", true)); // last row, selected
        CHECK(shows(c, 41, "A6"));
        actions = 0;
    }
    SUBCASE("dim, off, wake input is swallowed") {
        m.input(0, Knob::NONE, t + 1500);
        CHECK(m.power() == UI::Menu::DIM);
        m.input(0, Knob::NONE, t + 2500);
        CHECK(m.power() == UI::Menu::SLEEP);
        m.input(1, Knob::NONE, t + 2600);
        CHECK(m.power() == UI::Menu::AWAKE);
        CHECK(m.selected().label == std::string("Modus"));
    }
}

struct Bus : Sink<I2C::Request> {
    std::vector<I2C::Request> got;
    bool full() override { return false; }
    void push(I2C::Request &&rq) override { got.push_back(std::move(rq)); }
};

TEST_CASE("tool-libs: hmi: SSD1315") {
    Bus bus;
    SSD1315 d{bus};
    REQUIRE(!bus.got.empty());
    CHECK(bus.got[0].mem == 0x00);
    CHECK(bus.got[0].data[0] == 0xAE);
    bool chargepump = false;
    for (auto &r : bus.got) for (size_t i = 0; i + 1 < r.data.len; ++i)
        chargepump |= r.data[i] == 0x8D && r.data[i + 1] == 0x14;
    CHECK(chargepump);
    CHECK(bus.got.back().data[0] == 0xAF);

    auto pages = [&](uint32_t now) {
        bus.got.clear();
        d.flush(now);
        int n = 0;
        while (!bus.got.empty() && n < 20) {
            auto rq = std::move(bus.got.back());
            bus.got.clear();
            REQUIRE(rq.mem == 0x40);
            CHECK(rq.data.len == 128);
            ++n;
            d.callback(rq);
        }
        return n;
    };
    CHECK(pages(0) == 8); // everything once
    CHECK(pages(10) == 0); // nothing changed
    d.text(0, 16, "x");    // rows 18..22: page 2 only
    CHECK(pages(20) == 1);

    // a failed transfer (no callback) is retried after the timeout
    d.pixel(0, 63);
    bus.got.clear();
    d.flush(30);
    CHECK(bus.got.size() == 2);
    CHECK(bus.got[0].data[0] == (0xB0 | 7));
    bus.got.clear();
    d.flush(40);
    CHECK(bus.got.empty());
    CHECK(pages(30 + SSD1315::TIMEOUT_MS + 1) == 1);
}
