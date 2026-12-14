#include <doctest/doctest.h>
#include <utility>
#include <type_traits>
#include <utils/buffer.h>
#include <comm/frameregistry.h>

void getStart(Frame &f) {
    static bool frst = true;
    CHECK(f.id == 1);
    CHECK(f.unpack<bool>() == frst);
    frst = false;
}
void getPi(Frame &f) {
    CHECK(f.id == 10);
    CHECK(f.unpack<double>() == doctest::Approx(3.14));
}
struct Exp{
    bool frst = true;
    void getStart(Frame &f) {
        CHECK(f.id == 1);
        CHECK(f.unpack<bool>() == frst);
        frst = false;
    }
    void getPi(Frame &f) {
        CHECK(f.id == 10);
        CHECK(f.unpack<double>() == doctest::Approx(3.14));
    }
};
TEST_CASE("tool-libs: frame registry:") {
    FrameRegistry reg;
    SUBCASE("function handler") {
        reg.setHandler(1, getStart);
        reg.setHandler(10, getPi);
    }
    SUBCASE("method handler") {
        static Exp exp;
        reg.setHandler(1, exp, &Exp::getStart);
        reg.setHandler(10, exp, &Exp::getPi);
    }
    Frame e{1}, f{10}, g{1};
    e.pack(true);
    f.pack(3.14);
    g.pack(false);

    reg.handle(std::move(e));
    reg.handle(std::move(f));
    reg.handle(std::move(g));
}

static int calls;
static void countFrame(Frame &) { ++calls; }

TEST_CASE("tool-libs: frame registry: ids beyond 63 are ignored") {
    calls = 0;
    FrameRegistry reg;
    reg.setHandler(63, countFrame);
    reg.handle(Frame{63});
    reg.handle(Frame{64});
    reg.handle(Frame{255});
    CHECK(calls == 1);
}

TEST_CASE("tool-libs: frame registry: remove handler") {
    calls = 0;
    FrameRegistry reg;
    reg.setHandler(5, countFrame);
    reg.removeHandler(5);
    reg.handle(Frame{5});
    CHECK(calls == 0);
    reg.setHandler(5, countFrame); // can be registered again
    reg.handle(Frame{5});
    CHECK(calls == 1);
    static_assert(!std::is_copy_constructible_v<FrameRegistry>);
}

struct Checker {
    bool ok = true;
    bool check(Frame &) { return ok; }
};
struct DerivedChecker: Checker {};
struct Recorder {
    FrameRegistry::Result result{};
    int calls{};
    void observe(Frame &f, FrameRegistry::Result r) {
        result = r;
        ++calls;
        CHECK(f.b.len == 1); // payload still there after the handler
    }
};
TEST_CASE("tool-libs: frame registry: observer sees what became of a frame") {
    FrameRegistry reg;
    Recorder rec;
    reg.setObserver(rec, &Recorder::observe);
    DerivedChecker checker;
    reg.setHandler(2, checker, &Checker::check); // method of a base class
    reg.setHandler(3, [](Frame &f) { return f.unpack<uint8_t>() < 10; });
    reg.setHandler(4, [](Frame &f) { f.unpack<uint8_t>(); }); // void: accepts every frame

    reg.handle(std::move(Frame{1}.pack<uint8_t>(0)));
    CHECK(rec.result == FrameRegistry::UNHANDLED);
    reg.handle(std::move(Frame{2}.pack<uint8_t>(0)));
    CHECK(rec.result == FrameRegistry::ACCEPTED);
    checker.ok = false;
    reg.handle(std::move(Frame{2}.pack<uint8_t>(0)));
    CHECK(rec.result == FrameRegistry::REJECTED);
    reg.handle(std::move(Frame{3}.pack<uint8_t>(20)));
    CHECK(rec.result == FrameRegistry::REJECTED);
    reg.handle(std::move(Frame{3}.pack<uint8_t>(5)));
    CHECK(rec.result == FrameRegistry::ACCEPTED);
    reg.handle(std::move(Frame{4}.pack<uint8_t>(99)));
    CHECK(rec.result == FrameRegistry::ACCEPTED);
    CHECK(rec.calls == 6);
}
