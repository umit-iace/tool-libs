/** @file frameregistry.h
 *
 * Copyright (c) 2023 IACE
 */
#pragma once

#include <utils/buffer.h>

/** pyWisp communication frame */
struct Frame {
    /** buffer containing the Frame payload */
    Buffer<uint8_t> b = Buffer<uint8_t>(128);
    /** buffer id: [0..63] */
    uint8_t id{};
    /** construct Frame with given id */
    Frame(uint8_t id=0) : id(id) { }
    /** pack value into Frame
     *
     * use `pack<typename>(value)` to be explicit
     **/
    template<typename T>
    Frame &pack(T value) {
        const size_t sz = sizeof(T);
        assert(cursor.pack + sz <= b.size);
        // dropped if it doesn't fit, also in release builds (NDEBUG)
        if (cursor.pack + sz > b.size) return *this;
        memcpy(b.buf+cursor.pack, &value, sz);
        cursor.pack += sz;
        b.len += sz;
        return *this;
    }
    /** unpack into value from Frame
     *
     * use `unPack<typename>(location)` to be explicit
     */
    template<typename T>
    void unPack(T &value) {
        const size_t sz = sizeof(T);
        // only read data that was actually received
        assert(cursor.unpack + sz <= b.len);
        if (cursor.unpack + sz > b.len) return;
        memcpy(&value, b.buf + cursor.unpack, sz);
        cursor.unpack += sz;
    }
    /** return unpacked value from Frame
     *
     * can only be used explicitly as `unpack<typename>`
     */
    /** number of received bytes not unpacked yet */
    size_t remaining() const {
        return b.len > cursor.unpack ? b.len - cursor.unpack : 0;
    }
    template<typename T>
    T unpack() {
        const size_t sz = sizeof(T);
        // only read data that was actually received
        assert(cursor.unpack + sz <= b.len);
        T ret{};
        if (cursor.unpack + sz > b.len) return ret;
        memcpy(&ret, b.buf + cursor.unpack, sz);
        cursor.unpack += sz;
        return ret;
    }
private:
    struct {
        uint8_t pack, unpack;
    } cursor{};
};

/** Registry for dispatching frames to their registered destinations */
struct FrameRegistry {
    /** result of a handler call: a handler returning void accepts every Frame */
    template<typename F>
    static bool accepted(F &&call) {
        if constexpr (std::is_void_v<decltype(call())>) {
            call();
            return true;
        } else {
            return call();
        }
    }
    /** Virtual Base for a callable Frame handler */
    struct FrameHandler {
        virtual ~FrameHandler(){}
        /// false if the handler rejected the Frame, e.g. an invalid value
        virtual bool handle(Frame &f)=0;
    };
    /** what became of a Frame, given to the observer */
    enum Result : uint8_t {
        UNHANDLED, ///< no handler registered for its id
        REJECTED,  ///< its handler returned false
        ACCEPTED,  ///< its handler returned true or nothing
    };
    /** pure function FrameHandler, returning bool (false: rejected) or void (accepted) */
    template<typename R>
    struct FuncHandler: public FrameHandler {
        using Func = R (*)(Frame &f);
        Func func{};
        FuncHandler(Func f) : func(f) { }
        bool handle(Frame &f) override {
            return accepted([&] { return func(f); });
        }
    };
    /** class method FrameHandler, returning bool (false: rejected) or void (accepted) */
    template<typename T, typename R>
    struct MethodHandler: public FrameHandler {
        using Method = R (T::*)(Frame &f);
        T* base;
        Method method;
        MethodHandler(T* b, Method m) : base(b), method(m) { }
        bool handle(Frame &f) override {
            return accepted([&] { return (base->*method)(f); });
        }
    };

    /** number of possible Frame ids */
    static constexpr uint8_t IDS = 64;
    /** list of registered handlers */
    FrameHandler *list[IDS]{};
    /** register pure function FrameHandler for given id [0..63]
     *
     * a handler returning bool reports with false that it rejected the
     * Frame, e.g. an invalid value, it is then not confirmed to pyWisp
     */
    void setHandler(uint8_t id, bool (*f)(Frame &f)) {
        set(id, new FuncHandler<bool>(f));
    }
    /** register pure function FrameHandler for given id [0..63], accepts every Frame */
    void setHandler(uint8_t id, void (*f)(Frame &f)) {
        set(id, new FuncHandler<void>(f));
    }
    /** register class method FrameHandler for given id [0..63], see above */
    template<typename T, typename B, typename R>
    void setHandler(uint8_t id, T& base, R (B::*method)(Frame &f)) {
        set(id, new MethodHandler<T, R>(&base, method));
    }
    /** unregister the handler of given id, e.g. before its object dies
     *
     * don't call this from within the handler being removed
     */
    void removeHandler(uint8_t id) {
        if (id >= IDS) return;
        delete list[id];
        list[id] = nullptr;
    }
    /** whether a handler is registered for given id */
    bool hasHandler(uint8_t id) const {
        return id < IDS && list[id] != nullptr;
    }

    /** register a class method that sees every Frame after it is dispatched,
     * with what became of it, e.g. to check which frames arrived, replaces an
     * earlier one
     *
     * the handler has already unpacked the Frame, its payload is still in `f.b`
     */
    template<typename T>
    void setObserver(T& base, void (T::*method)(Frame &f, Result r)) {
        delete observer;
        observer = new ObserverHandler<T>(&base, method);
    }
    /** unregister the observer, e.g. before its object dies */
    void removeObserver() {
        delete observer;
        observer = nullptr;
    }

    /** handle given Frame and consume it
     *
     * you potentially have to call `.handle(std::move(frame))`
     * to have the compiler let you do this.
     */
    void handle(Frame &&f) {
        if (f.id >= IDS) return;
        FrameHandler *c = list[f.id];
        const Result r = !c ? UNHANDLED : c->handle(f) ? ACCEPTED : REJECTED;
        if (observer) observer->observe(f, r);
    }
    FrameRegistry() = default;
    // owns the handlers
    FrameRegistry(const FrameRegistry &) = delete;
    FrameRegistry& operator=(const FrameRegistry &) = delete;
    ~FrameRegistry() {
        for (auto &entry: list) {
            delete entry;
        }
        delete observer;
    }
private:
    struct Observer {
        virtual ~Observer(){}
        virtual void observe(Frame &f, Result r)=0;
    };
    template<typename T>
    struct ObserverHandler: public Observer {
        using Method = void (T::*)(Frame &f, Result r);
        T* base;
        Method method;
        ObserverHandler(T* b, Method m) : base(b), method(m) { }
        void observe(Frame &f, Result r) override {
            (base->*method)(f, r);
        }
    };
    Observer *observer{};
    void set(uint8_t id, FrameHandler *h) {
        assert(id < IDS && list[id] == nullptr);
        if (id >= IDS) {
            delete h;
            return;
        }
        delete list[id];
        list[id] = h;
    }
};
