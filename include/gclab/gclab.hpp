#pragma once
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <typeinfo>
#include <unordered_map>
#include <utility>
#include <vector>

#ifndef GCLAB_TRACK_IDLE
#define GCLAB_TRACK_IDLE 1
#endif
#ifndef GCLAB_DEBUG
#ifdef NDEBUG
#define GCLAB_DEBUG 0
#else
#define GCLAB_DEBUG 1
#endif
#endif

namespace gc {
class Visitor;
namespace detail {
struct Record;
struct Heap;
} // namespace detail
enum class Strategy { DFS, BFS };
enum class LogLevel { quiet, summary, verbose, trace };
using Size = std::size_t;
inline Size verify(std::ostream &out = std::cout);

class GCObject {
    friend struct detail::Heap;
    detail::Record *record_ = nullptr;

  public:
    GCObject() = default;
    GCObject(const GCObject &) = delete;
    GCObject &operator=(const GCObject &) = delete;
    virtual ~GCObject() = default;
    virtual void trace(Visitor &) const = 0;
    detail::Record *metadata() const noexcept { return record_; }
    Size id() const noexcept;

  protected:
    // Managed storage belongs to the heap. Disallow ordinary delete by clients.
    static void operator delete(void *p) noexcept { ::operator delete(p); }
};

namespace detail {
// Both roots and weak observers use this intrusive, independently removable hook.
struct Hook {
    Hook *prev = this;
    Hook *next = this;
    Record *target = nullptr;
    Hook() = default;
    void reset() noexcept {
        if (!target)
            return;
        prev->next = next;
        next->prev = prev;
        prev = next = this;
        target = nullptr;
    }
    void insert(Hook &after, Record *r) noexcept {
        target = r;
        prev = &after;
        next = after.next;
        prev->next = this;
        next->prev = this;
    }
    Hook(const Hook &h) noexcept {
        if (h.target)
            insert(*h.prev, h.target);
    }
    void take_position(Hook &old) noexcept {
        if (!old.target)
            return;
        target = old.target;
        prev = old.prev;
        next = old.next;
        prev->next = this;
        next->prev = this;
        old.target = nullptr;
        old.prev = old.next = &old;
    }
    Hook(Hook &&h) noexcept { take_position(h); }
    Hook &operator=(const Hook &h) noexcept {
        if (this != &h) {
            reset();
            if (h.target)
                insert(*h.prev, h.target);
        }
        return *this;
    }
    Hook &operator=(Hook &&h) noexcept {
        if (this != &h) {
            reset();
            take_position(h);
        }
        return *this;
    }
    ~Hook() { reset(); }
};
struct Site {
    std::string file;
    int line;
    Size allocated = 0, bytes = 0, freed = 0, survival_events = 0;
};
struct Record {
    Record *next = nullptr;
    Hook weak;
    std::unique_ptr<unsigned char[]> storage;
    void *address = nullptr;
    GCObject *object = nullptr;
    void (*finalize)(void *) noexcept = nullptr;
    Size id = 0, size = 0, born = 0;
#if GCLAB_TRACK_IDLE
    Size accessed = 0;
#endif
    const char *type = nullptr;
    std::string tag;
    Site *site = nullptr;
    bool marked = false, finalized = false;
};
inline Size &epoch() {
    static Size value = 0;
    return value;
}
inline void touch(const GCObject *obj) noexcept {
#if GCLAB_TRACK_IDLE
    if (obj)
        obj->metadata()->accessed = epoch();
#else
    (void)obj;
#endif
}
inline std::string label(const Record *r) {
    return (r->tag.empty() ? std::string(r->type) : r->tag) + "#" + std::to_string(r->id);
}
} // namespace detail
inline Size GCObject::id() const noexcept { return record_->id; }

template <class T> class gc_ptr : private detail::Hook {
    friend struct detail::Heap;
    gc_ptr(detail::Hook &anchor, detail::Record *r) { insert(anchor, r); }

  public:
    gc_ptr() = default;
    using detail::Hook::reset;
    T *get() const noexcept { return target ? static_cast<T *>(target->object) : nullptr; }
    T *operator->() const noexcept {
        auto p = get();
        detail::touch(p);
        return p;
    }
    explicit operator bool() const noexcept { return target != nullptr; }
};

template <class T> class member_ptr {
    T *ptr_ = nullptr;

  public:
    member_ptr() = default;
    template <class U> member_ptr(const gc_ptr<U> &p) : ptr_(p.get()) {}
    template <class U> member_ptr &operator=(const gc_ptr<U> &p) {
        ptr_ = p.get();
        return *this;
    }
    void reset() noexcept { ptr_ = nullptr; }
    T *get() const noexcept { return ptr_; }
    T *operator->() const noexcept {
        detail::touch(ptr_);
        return ptr_;
    }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }
};
template <class T> class weak_gc_ptr : private detail::Hook {
  public:
    weak_gc_ptr() = default;
    weak_gc_ptr(const gc_ptr<T> &p) {
        if (p)
            insert(p.get()->metadata()->weak, p.get()->metadata());
    }
    using detail::Hook::reset;
    T *get() const noexcept { return target ? static_cast<T *>(target->object) : nullptr; }
    T *operator->() const noexcept {
        auto p = get();
        detail::touch(p);
        return p;
    }
    explicit operator bool() const noexcept { return target != nullptr; }
};
class Visitor {
    std::function<void(GCObject *, const void *)> emit_;

  public:
    explicit Visitor(std::function<void(GCObject *, const void *)> emit) : emit_(std::move(emit)) {}
    template <class T> void visit(const member_ptr<T> &field) { emit_(field.get(), &field); }
};

struct Collection {
    Size number = 0, live = 0, freed = 0, live_bytes = 0, freed_bytes = 0, peak_worklist = 0, threshold = 0;
    double pause_us = 0;
    Strategy strategy = Strategy::DFS;
};
namespace detail {
inline const char *name(Strategy s) { return s == Strategy::DFS ? "DFS" : "BFS"; }
inline LogLevel env_level() {
    const char *value = std::getenv("GC_LOG");
    if (!value)
        return LogLevel::summary;
    if (std::strcmp(value, "quiet") == 0)
        return LogLevel::quiet;
    if (std::strcmp(value, "trace") == 0)
        return LogLevel::trace;
    if (std::strcmp(value, "verbose") == 0)
        return LogLevel::verbose;
    return LogLevel::summary;
}
struct Guard {
    bool &busy;
    explicit Guard(bool &flag) : busy(flag) {
        if (busy)
            throw std::logic_error("Reentrant GCLab operation");
        busy = true;
    }
    ~Guard() { busy = false; }
};
struct Heap {
    Record *head = nullptr;
    Hook roots;
    std::map<std::pair<std::string, int>, Site> sites;
    std::deque<Collection> log;
    Size count = 0, current_bytes = 0, peak_bytes = 0, allocated_bytes = 0, freed_bytes = 0;
    Size sequence = 0, minimum = 64, factor = 2, threshold = 64;
    bool automatic = true, busy = false, color = false, verify_before_collection = false;
    Strategy strategy = Strategy::DFS;
    LogLevel level = env_level();

    void update_threshold() {
        const Size max = std::numeric_limits<Size>::max();
        threshold = count > max / factor ? max : std::max(minimum, factor * count);
    }
    const char *prefix() const { return color ? "\033[36m[GC]\033[0m " : "[GC] "; }

    template <class T, class... Args>
    gc_ptr<T> allocate(const char *file, int line, const char *type, const std::string &tag, Args &&...args) {
        static_assert(std::is_base_of<GCObject, T>::value, "Managed type must derive from gc::GCObject");
        if (busy)
            throw std::logic_error("Allocation during trace, construction or finalization");
        if (automatic && count >= threshold)
            collect();
        Guard guard(busy);
        std::unique_ptr<Record> rec(new Record);
        rec->type = type;
        rec->tag = tag;
        auto entry = sites.emplace(std::make_pair(std::string(file), line), Site{file, line});
        rec->site = &entry.first->second;
        rec->size = sizeof(T);
        Size capacity = sizeof(T) + alignof(T) - 1;
        rec->storage.reset(new unsigned char[capacity]());
        void *buffer = rec->storage.get();
        rec->address = std::align(alignof(T), sizeof(T), buffer, capacity);
        T *object = ::new (rec->address) T(std::forward<Args>(args)...);
        rec->object = object;
        object->record_ = rec.get();
        rec->finalize = [](void *p) noexcept { static_cast<T *>(p)->~T(); };
        rec->born = epoch();
#if GCLAB_TRACK_IDLE
        rec->accessed = epoch();
#endif
        rec->id = ++sequence;
        rec->next = head;
        head = rec.release();
        ++count;
        ++head->site->allocated;
        head->site->bytes += sizeof(T);
        allocated_bytes += sizeof(T);
        current_bytes += sizeof(T);
        peak_bytes = std::max(peak_bytes, current_bytes);
        if (level == LogLevel::trace)
            std::cout << prefix() << "alloc " << label(head) << "\n";
        return gc_ptr<T>(roots, head);
    }

    // Reuse the allocation list links for the dead list: no O(N) scratch vector.
    void reclaim(Record *dead) noexcept {
        for (Record *r = dead; r; r = r->next)
            while (r->weak.next != &r->weak)
                r->weak.next->reset();
        for (Record *r = dead; r; r = r->next) {
            if (r->finalized)
                std::terminate();
            r->finalized = true;
            r->finalize(r->address);
        }
        while (dead) {
            Record *next = dead->next;
            if (level == LogLevel::trace)
                std::cout << prefix() << "free #" << dead->id << "\n";
#if GCLAB_DEBUG
            volatile unsigned char *bytes = static_cast<unsigned char *>(dead->address);
            for (Size i = 0; i < dead->size; ++i)
                bytes[i] = 0xDD;
#endif
            ++dead->site->freed;
            freed_bytes += dead->size;
            current_bytes -= dead->size;
            --count;
            delete dead;
            dead = next;
        }
    }
    Collection collect() {
        if (verify_before_collection)
            gc::verify();
        Guard guard(busy);
        using Clock = std::chrono::steady_clock;
        auto start = Clock::now();
        Collection c;
        c.strategy = strategy;
        std::deque<Record *> pending;
        auto discover = [&](Record *r) {
            if (!r || r->marked)
                return;
            pending.push_back(r);
            r->marked = true;
            ++c.live;
            c.live_bytes += r->size;
            c.peak_worklist = std::max(c.peak_worklist, pending.size());
            if (level == LogLevel::trace)
                std::cout << prefix() << "mark " << label(r) << "\n";
        };
        try {
            Record *source = nullptr;
            Visitor visitor([&](GCObject *obj, const void *) {
                if (level == LogLevel::trace)
                    std::cout << prefix() << "edge #" << source->id << " -> #" << (obj ? obj->id() : 0)
                              << "\n";
                if (obj)
                    discover(obj->metadata());
            });
            for (auto *h = roots.next; h != &roots; h = h->next)
                discover(h->target);
            while (!pending.empty()) {
                if (strategy == Strategy::DFS) {
                    source = pending.back();
                    pending.pop_back();
                } else {
                    source = pending.front();
                    pending.pop_front();
                }
                source->object->trace(visitor);
            }
            // Ensure log allocation succeeds before committing the sweep.
            log.emplace_back();
        } catch (...) {
            for (auto *r = head; r; r = r->next)
                r->marked = false;
            throw;
        }
        Record *dead = nullptr;
        Record **link = &head;
        while (*link) {
            Record *r = *link;
            if (r->marked) {
                ++r->site->survival_events;
                r->marked = false;
                link = &r->next;
            } else {
                *link = r->next;
                r->next = dead;
                dead = r;
            }
        }
        c.freed = count - c.live;
        c.freed_bytes = current_bytes - c.live_bytes;
        reclaim(dead);
        c.number = ++epoch();
        update_threshold();
        c.threshold = threshold;
        c.pause_us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        log.back() = c;
        if (level >= LogLevel::summary)
            std::cout << prefix() << "collect #" << c.number << ": freed " << c.freed << " (" << c.freed_bytes
                      << " B), live " << c.live << " (" << c.live_bytes << " B), pause " << c.pause_us
                      << " us, worklist peak " << c.peak_worklist << ", " << name(strategy) << ", threshold "
                      << threshold << "\n";
        if (level >= LogLevel::verbose)
            std::cout << prefix() << "total allocated " << allocated_bytes << " B, peak " << peak_bytes
                      << " B\n";
        return c;
    }
    ~Heap() {
        busy = true;
        if (level != LogLevel::quiet) {
            std::cout << prefix() << "exit: still allocated " << count << ", allocated " << allocated_bytes
                      << " B, freed " << freed_bytes << " B, peak " << peak_bytes << " B, collections "
                      << log.size() << "\n";
            for (auto *r = head; r; r = r->next)
                std::cout << "  OUTSTANDING " << label(r) << " " << r->size << " B  alloc " << r->site->file
                          << ":" << r->site->line << "\n";
        }
        while (roots.next != &roots)
            roots.next->reset();
        reclaim(head);
    }
};
inline Heap &heap() {
    static Heap h;
    return h;
}
} // namespace detail

inline Collection collect() { return detail::heap().collect(); }
inline void set_strategy(Strategy s) { detail::heap().strategy = s; }
inline void set_log_level(LogLevel level) { detail::heap().level = level; }
inline void set_color(bool on) { detail::heap().color = on; }
inline void set_verify(bool on) { detail::heap().verify_before_collection = on; }
struct Totals {
    Size objects, bytes, peak_bytes, allocated_bytes, freed_bytes, collections;
};
inline Totals totals() {
    const auto &h = detail::heap();
    return {h.count, h.current_bytes, h.peak_bytes, h.allocated_bytes, h.freed_bytes, h.log.size()};
}
inline void configure(Size minimum, Size factor, bool automatic = true) {
    if (!minimum || factor < 2)
        throw std::invalid_argument("minimum >= 1 and growth factor >= 2 required");
    auto &h = detail::heap();
    h.minimum = minimum;
    h.factor = factor;
    h.automatic = automatic;
    h.update_threshold();
}
template <class T, class... Args> gc_ptr<T> gc_new(Args &&...args) {
    return detail::heap().allocate<T>("<gc_new>", 0, typeid(T).name(), "", std::forward<Args>(args)...);
}
namespace detail {
// A trailing sentinel makes zero-constructor-argument macros valid ISO C++17.
template <class T, class Tuple, Size... I>
gc_ptr<T> construct(const char *file, int line, const char *type, const std::string &tag, Tuple &&values,
                    std::index_sequence<I...>) {
    return heap().allocate<T>(file, line, type, tag, std::get<I>(std::forward<Tuple>(values))...);
}
template <class T, class... Args>
gc_ptr<T> from_site(const char *file, int line, const char *type, const std::string &tag, Args &&...args) {
    return construct<T>(file, line, type, tag, std::forward_as_tuple(std::forward<Args>(args)...),
                        std::make_index_sequence<sizeof...(args) - 1>{});
}
} // namespace detail
#define GCLAB_ALLOC_SITE(tag, T, ...) ::gc::detail::from_site<T>(__FILE__, __LINE__, #T, tag, __VA_ARGS__)
#define GC_NEW(...) GCLAB_ALLOC_SITE("", __VA_ARGS__, nullptr)
#define GC_NEW_NAMED(...) GCLAB_ALLOC_SITE(__VA_ARGS__, nullptr)

namespace detail {
// Diagnostics take their own snapshot so they cannot change collector marks or ages.
struct Graph {
    std::vector<Record *> nodes;
    std::unordered_map<const GCObject *, Size> index;
    std::vector<std::vector<Size>> edges;
    std::vector<Size> roots, parent;
    Size none() const { return nodes.size(); }
    Graph() {
        auto &h = heap();
        Guard guard(h.busy);
        for (auto *r = h.head; r; r = r->next)
            nodes.push_back(r);
        std::reverse(nodes.begin(), nodes.end());
        for (Size i = 0; i < nodes.size(); ++i)
            index.emplace(nodes[i]->object, i);
        edges.resize(nodes.size());
        Size source = 0;
        Visitor v([&](GCObject *obj, const void *) {
            if (obj)
                edges[source].push_back(index.at(obj));
        });
        for (; source < nodes.size(); ++source)
            nodes[source]->object->trace(v);
        for (auto *root = h.roots.next; root != &h.roots; root = root->next)
            roots.push_back(index.at(root->target->object));
        parent.assign(nodes.size(), none());
        std::deque<Size> q;
        for (Size i : roots)
            if (parent[i] == none()) {
                parent[i] = i;
                q.push_back(i);
            }
        while (!q.empty()) {
            Size i = q.front();
            q.pop_front();
            for (Size j : edges[i])
                if (parent[j] == none()) {
                    parent[j] = i;
                    q.push_back(j);
                }
        }
    }
    bool live(Size i) const { return parent[i] != none(); }

    void cycles(std::ostream &out) const {
        // DFS frames retain the next edge to inspect, replacing recursive Tarjan calls.
        struct Frame {
            Size node, next;
        };
        std::vector<Frame> frames;
        std::vector<Size> index_no(none(), none()), low(none()), stack;
        std::vector<bool> on(none(), false);
        Size serial = 0;
        auto enter = [&](Size v) {
            index_no[v] = low[v] = serial++;
            stack.push_back(v);
            on[v] = true;
            frames.push_back({v, 0});
        };
        for (Size start = 0; start < none(); ++start) {
            if (live(start) || index_no[start] != none())
                continue;
            enter(start);
            while (!frames.empty()) {
                auto &frame = frames.back();
                Size v = frame.node;
                if (frame.next < edges[v].size()) {
                    Size w = edges[v][frame.next++];
                    if (live(w))
                        continue;
                    if (index_no[w] == none())
                        enter(w);
                    else if (on[w])
                        low[v] = std::min(low[v], index_no[w]);
                    continue;
                }
                if (low[v] == index_no[v]) {
                    std::vector<Size> group;
                    Size w;
                    do {
                        w = stack.back();
                        stack.pop_back();
                        on[w] = false;
                        group.push_back(w);
                    } while (w != v);
                    bool self =
                        group.size() == 1 && std::find(edges[v].begin(), edges[v].end(), v) != edges[v].end();
                    if (group.size() > 1 || self) {
                        std::reverse(group.begin(), group.end());
                        out << "  garbage cycle: ";
                        for (Size i = 0; i < group.size(); ++i) {
                            if (i)
                                out << (group.size() == 2 ? " <-> " : ", ");
                            out << label(nodes[group[i]]);
                        }
                        if (self)
                            out << " (self-loop)";
                        else if (group.size() > 2)
                            out << " (strongly connected group)";
                        out << "\n";
                    }
                }
                frames.pop_back();
                if (!frames.empty()) {
                    Size p = frames.back().node;
                    low[p] = std::min(low[p], low[v]);
                }
            }
        }
    }
};
inline std::string dot_quote(const std::string &value) {
    std::string escaped = "\"";
    for (char ch : value) {
        if (ch == '\\' || ch == '"')
            escaped.push_back('\\');
        if (ch == '\n' || ch == '\r')
            escaped += "\\n";
        else
            escaped.push_back(ch);
    }
    return escaped + "\"";
}
} // namespace detail

inline std::vector<Size> analyze(std::ostream &out = std::cout) {
    detail::Graph g;
    std::vector<Size> garbage;
    for (Size i = 0; i < g.none(); ++i)
        if (!g.live(i))
            garbage.push_back(g.nodes[i]->id);
    out << "[GC] analyze: " << g.none() << " objects, " << g.none() - garbage.size() << " reachable, "
        << garbage.size() << " unreachable\n";
    for (Size i = 0; i < g.none(); ++i)
        if (!g.live(i)) {
            auto r = g.nodes[i];
            out << "  UNREACHABLE  " << detail::label(r) << "  " << r->size << " B  alloc " << r->site->file
                << ":" << r->site->line << "\n";
        }
    g.cycles(out);
    return garbage;
}
inline void report_heap(std::ostream &out = std::cout) {
    detail::Graph g;
    out << "[GC] heap\n  id  type  tag  bytes  site  age  state\n";
    for (Size i = 0; i < g.none(); ++i) {
        auto r = g.nodes[i];
        out << "  #" << r->id << "  " << r->type << "  " << (r->tag.empty() ? "-" : r->tag) << "  " << r->size
            << "  " << r->site->file << ":" << r->site->line << "  " << detail::epoch() - r->born << "  "
            << (g.live(i) ? "ALIVE" : "UNREACHABLE") << "\n";
    }
}
inline void why_alive(const GCObject *target, std::ostream &out = std::cout) {
    if (!target) {
        out << "[GC] why_alive: null observer\n";
        return;
    }
    detail::Graph g;
    Size i = g.index.at(target);
    out << "[GC] why_alive " << detail::label(g.nodes[i]) << ": ";
    if (!g.live(i)) {
        out << "unreachable from every root\n";
        return;
    }
    std::vector<Size> path;
    while (g.parent[i] != i) {
        path.push_back(i);
        i = g.parent[i];
    }
    out << "root " << detail::label(g.nodes[i]);
    for (auto it = path.rbegin(); it != path.rend(); ++it)
        out << " -> " << detail::label(g.nodes[*it]);
    out << "\n";
}
template <class Handle>
inline auto why_alive(const Handle &h, std::ostream &out = std::cout) -> decltype(h.get(), void()) {
    why_alive(h.get(), out);
}

inline void report_retention(Size top = 5, std::ostream &out = std::cout) {
    detail::Graph g;
    const Size unowned = g.roots.size(), shared = unowned + 1;
    std::vector<Size> owner(g.none(), unowned), objects(unowned, 0), bytes(unowned, 0), ranking;
    std::deque<Size> pending;
    auto offer = [&](Size node, Size candidate) {
        Size previous = owner[node];
        if (previous == shared || previous == candidate)
            return;
        owner[node] = previous == unowned ? candidate : shared;
        pending.push_back(node);
    };
    for (Size i = 0; i < g.roots.size(); ++i) {
        offer(g.roots[i], i);
        ranking.push_back(i);
    }
    while (!pending.empty()) {
        Size v = pending.front();
        pending.pop_front();
        for (Size w : g.edges[v])
            offer(w, owner[v]);
    }
    for (Size i = 0; i < g.none(); ++i)
        if (owner[i] < unowned) {
            ++objects[owner[i]];
            bytes[owner[i]] += g.nodes[i]->size;
        }
    std::stable_sort(ranking.begin(), ranking.end(), [&](Size a, Size b) { return bytes[a] > bytes[b]; });
    out << "[GC] retention: exclusive objects and bytes per root handle\n";
    for (Size rank = 0; rank < std::min(top, ranking.size()); ++rank) {
        Size i = ranking[rank];
        out << "  root[" << i + 1 << "] " << detail::label(g.nodes[g.roots[i]]) << ": " << objects[i]
            << " objects, " << bytes[i] << " B\n";
    }
}
inline void report_idle(Size epochs, std::ostream &out = std::cout) {
#if GCLAB_TRACK_IDLE
    detail::Graph g;
    out << "[GC] idle: reachable, no observed -> access for at least " << epochs << " collections\n";
    for (Size i = 0; i < g.none(); ++i) {
        auto r = g.nodes[i];
        Size age = detail::epoch() - r->accessed;
        if (g.live(i) && age >= epochs)
            out << "  IDLE " << detail::label(r) << "  " << age << " collections\n";
    }
#else
    (void)epochs;
    out << "[GC] idle tracking disabled at compile time\n";
#endif
}
inline void report_sites(Size top = 5, std::ostream &out = std::cout) {
    std::vector<const detail::Site *> sites;
    for (const auto &entry : detail::heap().sites)
        if (entry.second.allocated)
            sites.push_back(&entry.second);
    for (bool by_bytes : {true, false}) {
        std::stable_sort(sites.begin(), sites.end(), [&](const detail::Site *a, const detail::Site *b) {
            return by_bytes ? a->bytes > b->bytes : a->allocated > b->allocated;
        });
        out << "[GC] sites by " << (by_bytes ? "bytes" : "count")
            << "  allocated  bytes  outstanding:freed  survival-events:free-events\n";
        for (Size i = 0; i < std::min(top, sites.size()); ++i) {
            auto s = sites[i];
            out << "  " << s->file << ":" << s->line << "  " << s->allocated << "  " << s->bytes << "  "
                << s->allocated - s->freed << ":" << s->freed << "  " << s->survival_events << ":" << s->freed
                << "\n";
        }
    }
}
inline Size verify(std::ostream &out) {
    auto &h = detail::heap();
    detail::Guard guard(h.busy);
    std::unordered_map<std::uintptr_t, detail::Record *> addresses;
    for (auto *r = h.head; r; r = r->next) {
        addresses[reinterpret_cast<std::uintptr_t>(r->address)] = r;
        addresses[reinterpret_cast<std::uintptr_t>(r->object)] = r;
    }
    Size warnings = 0;
    for (auto *r = h.head; r; r = r->next) {
        std::set<const void *> reported;
        Visitor visitor([&](GCObject *, const void *field) { reported.insert(field); });
        r->object->trace(visitor);
        auto bytes = static_cast<const unsigned char *>(r->address);
        for (Size i = 0; i + sizeof(std::uintptr_t) <= r->size; i += alignof(void *)) {
            if (reported.count(bytes + i))
                continue;
            std::uintptr_t word = 0;
            std::memcpy(&word, bytes + i, sizeof(word));
            auto found = addresses.find(word);
            if (found != addresses.end()) {
                ++warnings;
                out << "[GC] possible missing member_ptr in trace(): " << detail::label(r) << " offset " << i
                    << " resembles " << detail::label(found->second) << "\n";
            }
        }
    }
    return warnings;
}
inline void export_dot(const std::string &path) {
    detail::Graph g;
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.open(path);
    out << "digraph heap {\n  rankdir=LR;\n";
    for (Size i = 0; i < g.none(); ++i) {
        out << "  n" << i << " [style=filled,fillcolor=" << (g.live(i) ? "palegreen" : "lightcoral")
            << ",label=" << detail::dot_quote(detail::label(g.nodes[i])) << "];\n";
        for (Size j : g.edges[i])
            out << "  n" << i << " -> n" << j << ";\n";
    }
    for (Size i = 0; i < g.roots.size(); ++i)
        out << "  r" << i << " [shape=box,label=\"root " << i + 1 << "\"]; r" << i << " -> n" << g.roots[i]
            << ";\n";
    out << "}\n";
    out.close();
}
inline void export_csv(const std::string &path) {
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.open(path);
    out << "collection,strategy,live,freed,live_bytes,freed_bytes,pause_us,peak_worklist,next_threshold\n";
    for (const auto &c : detail::heap().log)
        out << c.number << ',' << detail::name(c.strategy) << ',' << c.live << ',' << c.freed << ','
            << c.live_bytes << ',' << c.freed_bytes << ',' << c.pause_us << ',' << c.peak_worklist << ','
            << c.threshold << '\n';
    out.close();
}
} // namespace gc
