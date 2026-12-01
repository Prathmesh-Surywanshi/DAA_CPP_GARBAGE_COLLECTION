#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <deque>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace heaplab {
class Heap;
class Visitor;
class Object {
    friend class Heap;
    Heap* owner_ = nullptr;
    bool marked_ = false;
    std::size_t id_ = 0;
public:
    Object() = default;
    Object(const Object&) = delete;
    Object& operator=(const Object&) = delete;
    virtual ~Object() = default;
    virtual void trace(Visitor&) const = 0;
    std::size_t id() const { return id_; }
};

// External strong references form a doubly linked list per heap.
struct RootLink {
    RootLink* prev = this;
    RootLink* next = this;
    Object* target = nullptr;
    void unlink() noexcept {
        prev->next = next;
        next->prev = prev;
        prev = next = this;
        target = nullptr;
    }
    void attach(RootLink& anchor, Object* object) noexcept {
        target = object;
        next = anchor.next;
        prev = &anchor;
        next->prev = this;
        prev->next = this;
    }
};

template<class T> class Root : private RootLink {
    friend class Heap;
    Root(RootLink& anchor, T* object) { attach(anchor, object); }
    void copy(const Root& other) noexcept {
        if (other.target) attach(*other.prev, other.target);
    }
public:
    Root() = default;
    Root(const Root& other) noexcept { copy(other); }
    Root(Root&& other) noexcept { copy(other); other.reset(); }
    Root& operator=(const Root& other) noexcept {
        if (this != &other) { reset(); copy(other); }
        return *this;
    }
    Root& operator=(Root&& other) noexcept {
        if (this != &other) { reset(); copy(other); other.reset(); }
        return *this;
    }
    ~Root() { reset(); }
    void reset() noexcept { unlink(); }
    T* get() const { return static_cast<T*>(target); }
    T* operator->() const { return get(); }
    explicit operator bool() const { return target != nullptr; }
};

template<class T> class Member {
    T* target_ = nullptr;
public:
    Member() = default;
    explicit Member(const Root<T>& root) : target_(root.get()) {}
    T* get() const { return target_; }
};

class Visitor {
    virtual void edge(Object*) = 0;
public:
    virtual ~Visitor() = default;
    template<class T> void visit(const Member<T>& field) { edge(field.get()); }
};
enum class Order { dfs, bfs };
struct Event {
    const char* kind;
    std::size_t from, to;
    bool discovered;
};
struct Stats {
    std::size_t before = 0, roots = 0, live = 0, freed = 0, edges = 0, frontier = 0;
    double micros = 0;
};

class Heap {
    RootLink roots_;
    std::vector<std::unique_ptr<Object>> objects_;
    std::size_t next_id_ = 1, minimum_, factor_, threshold_;
    std::size_t peak_ = 0, cycles_ = 0;
    double total_us_ = 0;
    bool automatic_, busy_ = false;
    static double clock_micros() {
#ifdef _WIN32
        // Some older MinGW steady_clock implementations round to milliseconds.
        static const double scale = [] {
            LARGE_INTEGER frequency;
            QueryPerformanceFrequency(&frequency);
            return 1000000.0 / frequency.QuadPart;
        }();
        LARGE_INTEGER ticks;
        QueryPerformanceCounter(&ticks);
        return ticks.QuadPart * scale;
#else
        return std::chrono::duration<double, std::micro>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
    }

    class Marker final : public Visitor {
        Heap& heap_;
        std::vector<Event>* log_;
        std::size_t current_ = 0;
        void edge(Object* target) override {
            ++stats.edges;
            discover(target, "edge", current_);
        }
    public:
        Stats stats;
        std::deque<Object*> pending;
        Marker(Heap& heap, std::vector<Event>* log) : heap_(heap), log_(log) {}
        void emit(const char* kind, std::size_t from, std::size_t to, bool fresh = false) {
            if (log_) log_->push_back({kind, from, to, fresh});
        }
        void discover(Object* object, const char* kind, std::size_t from) {
            if (object && object->owner_ != &heap_)
                throw std::logic_error("Each traced reference must belong to the same heap");
            bool fresh = object && !object->marked_;
            emit(kind, from, object ? object->id_ : 0, fresh);
            if (fresh) {
                pending.push_back(object);
                object->marked_ = true;
                ++stats.live;
                stats.frontier = std::max(stats.frontier, pending.size());
            }
        }
        void drain(Order order) {
            while (!pending.empty()) {
                Object* object;
                if (order == Order::dfs) { object = pending.back(); pending.pop_back(); }
                else { object = pending.front(); pending.pop_front(); }
                current_ = object->id_;
                emit("visit", 0, current_);
                object->trace(*this);
            }
        }
    };
public:
    explicit Heap(bool automatic = true, std::size_t minimum = 64, std::size_t factor = 2)
        : minimum_(minimum), factor_(factor), threshold_(minimum), automatic_(automatic) {
        if (!minimum || factor < 2) throw std::invalid_argument("minimum >= 1 and factor >= 2 required");
    }
    Heap(const Heap&) = delete;
    Heap& operator=(const Heap&) = delete;
    ~Heap() {
        while (roots_.next != &roots_) roots_.next->unlink();
    }
    template<class T, class... Args> Root<T> make(Args&&... args) {
        if (busy_) throw std::logic_error("Allocation during collection");
        if (automatic_ && size() >= threshold_) collect();
        std::unique_ptr<T> object(new T(std::forward<Args>(args)...));
        T* raw = object.get();
        raw->owner_ = this;
        raw->id_ = next_id_++;
        objects_.push_back(std::move(object));
        peak_ = std::max(peak_, size());
        return Root<T>(roots_, raw);
    }
    Stats collect(Order order = Order::dfs, std::vector<Event>* log = nullptr) {
        if (busy_) throw std::logic_error("Recursive collection");
        auto start = clock_micros();
        Marker marker(*this, log);
        marker.stats.before = size();
        busy_ = true;
        try {
            for (auto* root = roots_.next; root != &roots_; root = root->next) {
                ++marker.stats.roots;
                marker.discover(root->target, "root", 0);
            }
            marker.drain(order);
            // Reserve all replay events before releasing any objects.
            if (log) log->reserve(log->size() + size());
            auto dead = [&](const std::unique_ptr<Object>& object) {
                bool reclaim = !object->marked_;
                marker.emit(reclaim ? "free" : "keep", 0, object->id_);
                object->marked_ = false;
                return reclaim;
            };
            objects_.erase(std::remove_if(objects_.begin(), objects_.end(), dead), objects_.end());
        } catch (...) {
            for (const auto& object : objects_) object->marked_ = false;
            busy_ = false;
            throw;
        }
        busy_ = false;
        auto& s = marker.stats;
        s.freed = s.before - size();
        const auto limit = std::numeric_limits<std::size_t>::max();
        threshold_ = size() > limit / factor_ ? limit : std::max(minimum_, factor_ * size());
        s.micros = clock_micros() - start;
        total_us_ += s.micros;
        ++cycles_;
        return s;
    }
    std::size_t size() const { return objects_.size(); }
    std::size_t peak() const { return peak_; }
    std::size_t cycles() const { return cycles_; }
    std::size_t threshold() const { return threshold_; }
    double total_micros() const { return total_us_; }
};
} // namespace heaplab
