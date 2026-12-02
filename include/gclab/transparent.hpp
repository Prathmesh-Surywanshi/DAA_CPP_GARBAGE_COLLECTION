// Include in exactly ONE translation unit. Global replacement operators have external linkage.

#pragma once
#if !defined(__GNUC__) || (!defined(__i386__) && !defined(__x86_64__)) ||                                    \
    (!defined(_WIN32) && !defined(__linux__))
#error "GCLab transparent mode supports GCC/Clang on x86/x86-64 Windows (MinGW) and Linux."
#endif
#include <algorithm>
#include <cinttypes>
#include <csetjmp>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <new>
#include <utility>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <malloc.h>
#else
#include <pthread.h>
extern "C" char __data_start, _end, __executable_start, etext;
#endif

namespace gclab {
struct Site {
    const char *file;
    int line;
};
struct Summary {
    std::size_t blocks, reachable, unreachable, cycles;
    bool complete;
};
enum class Status { absent, reachable, unreachable };
namespace detail {
using Word = std::uintptr_t;
using Size = std::size_t;
constexpr Size none = std::numeric_limits<Size>::max();

// Every container in this mode uses malloc, including map nodes and graph scratch space.

template <class T> struct PrivateAllocator {
    using value_type = T;
    PrivateAllocator() noexcept = default;
    template <class U> PrivateAllocator(const PrivateAllocator<U> &) noexcept {}
    T *allocate(Size n) {
        if (n > none / sizeof(T))
            throw std::bad_alloc();
        void *p = std::malloc(n ? n * sizeof(T) : 1);
        if (!p)
            throw std::bad_alloc();
        return static_cast<T *>(p);
    }
    void deallocate(T *p, Size) noexcept { std::free(p); }
};
template <class T, class U> bool operator==(PrivateAllocator<T>, PrivateAllocator<U>) { return true; }
template <class T, class U> bool operator!=(PrivateAllocator<T>, PrivateAllocator<U>) { return false; }
template <class T> using Vec = std::vector<T, PrivateAllocator<T>>;
struct Block {
    Size id, bytes;
    Site site;
    void *caller;
    bool program;
};
using Entry = std::pair<const Word, Block>;
using Registry = std::map<Word, Block, std::less<Word>, PrivateAllocator<Entry>>;
struct Row {
    Word base;
    Block block;
    Vec<Size> edges;
    Size parent = none;
    const char *root = nullptr;
};
struct Snapshot {
    Vec<Row> rows; // Sorted by base address; the containing interval is the predecessor. and working
    Size containing(Word word) const {
        auto it =
            std::upper_bound(rows.begin(), rows.end(), word, [](Word w, const Row &r) { return w < r.base; });
        if (it == rows.begin())
            return none;
        --it;
        return word - it->base < std::max<Size>(1, it->block.bytes) ? Size(it - rows.begin()) : none;
    }
};
struct State {
    Registry blocks;
    Snapshot last;
    Size next_id = 1;
};
inline State *&state_ptr() {
    static State *ptr = nullptr;
    return ptr;
}
inline bool &in_main() {
    static bool value = false;
    return value;
}
inline bool &finished() {
    static bool value = false;
    return value;
}
inline bool &busy() {
    static bool value = false;
    return value;
}
struct Guard {
    Guard() { busy() = true; }
    ~Guard() { busy() = false; }
};
inline void location(const Block &b) {
    if (b.site.file)
        std::printf("%s:%d", b.site.file, b.site.line);
    else
        std::printf("caller=%p", b.caller);
}
inline void print_block(const char *label, const Block &b) {
    std::printf("  %s #%" PRIuPTR " %" PRIuPTR " B ", label, (std::uintptr_t)b.id, (std::uintptr_t)b.bytes);
    location(b);
    std::putchar('\n');
}
inline void exit_report() {
    Guard guard;
    finished() = true;
    auto *state = state_ptr();
    if (!state)
        return;
    std::puts("[exit] outstanding allocations only");
    for (bool program : {true, false}) {
        Size count = 0, bytes = 0;
        for (const auto &entry : state->blocks) {
            const Block &b = entry.second;
            if (b.program != program)
                continue;
            ++count;
            bytes += b.bytes;
            print_block(program ? "program" : "startup/runtime", b);
        }
        std::printf("  %s outstanding=%" PRIuPTR " bytes=%" PRIuPTR "\n",
                    program ? "program" : "startup/runtime", (std::uintptr_t)count, (std::uintptr_t)bytes);
    }
    state_ptr() = nullptr;
    state->~State();
    std::free(state); // Release only the tracker's private bookkeeping.
}
inline State &state() {
    if (!state_ptr()) {
        void *storage = std::malloc(sizeof(State));
        if (!storage)
            throw std::bad_alloc();
        State *fresh = ::new (storage) State{};
        if (std::atexit(exit_report) != 0) {
            fresh->~State();
            std::free(storage);
            throw std::bad_alloc();
        }
        state_ptr() = fresh;
    }
    return *state_ptr();
}
inline bool program_site(void *caller) {
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION info{};
    return VirtualQuery(caller, &info, sizeof(info)) && info.AllocationBase == GetModuleHandleA(nullptr);
#else
    Word address = reinterpret_cast<Word>(caller);
    return address >= reinterpret_cast<Word>(&__executable_start) && address < reinterpret_cast<Word>(&etext);
#endif
}
inline void *raw_alloc(Size size, Size alignment) {
    size = std::max<Size>(size, 1);
    if (!alignment)
        return std::malloc(size);
    if (alignment > none - sizeof(void *) || size > none - alignment - sizeof(void *))
        return nullptr;
    void *storage = std::malloc(size + alignment + sizeof(void *));
    if (!storage)
        return nullptr;
    Word adjusted = (reinterpret_cast<Word>(storage) + sizeof(void *) + alignment - 1) & ~(alignment - 1);
    std::memcpy(reinterpret_cast<void *>(adjusted - sizeof(void *)), &storage, sizeof(storage));
    return reinterpret_cast<void *>(adjusted);
}
inline void raw_free(void *p, bool aligned) noexcept {
    if (aligned)
        std::memcpy(&p, static_cast<unsigned char *>(p) - sizeof(void *), sizeof(p));
    std::free(p);
}
inline void *allocate(Size bytes, Size alignment, Site site, void *caller) {
    for (;;) {
        void *p = raw_alloc(bytes, alignment);
        if (p) {
            if (busy() || finished())
                return p;
            try {
                Guard guard;
                auto &s = state();
                s.blocks.emplace(reinterpret_cast<Word>(p),
                                 Block{s.next_id++, bytes, site, caller,
                                       in_main() && (site.file || program_site(caller))});
                return p;
            } catch (const std::bad_alloc &) {
                raw_free(p, alignment != 0);
            }
        }
        auto handler = std::get_new_handler();
        if (!handler)
            throw std::bad_alloc();
        handler();
    }
}
inline void release(void *p, bool aligned = false) noexcept {
    if (!p)
        return;
    if (!busy() && state_ptr()) {
        Guard guard;
        state_ptr()->blocks.erase(reinterpret_cast<Word>(p));
    }
    raw_free(p, aligned);
}
template <class F> void scan_words(Word begin, Word end, F accept) {
    constexpr Word step = sizeof(Word);
    Word at = (begin + step - 1) & ~(step - 1);
    for (; at <= end && end - at >= step; at += step) {
        Word candidate;
        std::memcpy(&candidate, reinterpret_cast<const void *>(at), step);
        accept(candidate);
    }
}
template <class F> void global_words(F accept) {
#ifdef _WIN32
    auto *base = reinterpret_cast<const unsigned char *>(GetModuleHandleA(nullptr));
    auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
    auto *section = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        if (std::memcmp(section->Name, ".data\0", 6) && std::memcmp(section->Name, ".bss\0", 5))
            continue;
        Word begin = reinterpret_cast<Word>(base) + section->VirtualAddress;
        scan_words(begin, begin + section->Misc.VirtualSize, accept);
    }
#else
    scan_words(reinterpret_cast<Word>(&__data_start), reinterpret_cast<Word>(&_end), accept);
#endif
}
inline Word stack_top(Word frame) {
#ifdef _WIN32
    auto *tib = reinterpret_cast<NT_TIB *>(NtCurrentTeb());
    Word low = reinterpret_cast<Word>(tib->StackLimit), high = reinterpret_cast<Word>(tib->StackBase);
#else
    pthread_attr_t attr;
    if (pthread_getattr_np(pthread_self(), &attr))
        return 0;
    void *base = nullptr;
    Size length = 0;
    int result = pthread_attr_getstack(&attr, &base, &length);
    pthread_attr_destroy(&attr);
    if (result)
        return 0;
    Word low = reinterpret_cast<Word>(base), high = low + length;
#endif
    return low <= frame && frame < high ? high : 0;
}
inline Size cycles(const Snapshot &graph) {
    // Iterative Tarjan DFS restricted to the unmarked subgraph.
    struct Frame {
        Size vertex, edge;
    };
    Size n = graph.rows.size(), serial = 0, groups = 0;
    Vec<Size> order(n, none), low(n), active;
    Vec<unsigned char> on(n);
    Vec<Frame> frames;
    auto enter = [&](Size v) {
        order[v] = low[v] = serial++;
        active.push_back(v);
        on[v] = 1;
        frames.push_back({v, 0});
    };
    for (Size start = 0; start < n; ++start) {
        if (graph.rows[start].parent != none || order[start] != none)
            continue;
        enter(start);
        while (!frames.empty()) {
            Frame &f = frames.back();
            Size v = f.vertex;
            const auto &edges = graph.rows[v].edges;
            if (f.edge < edges.size()) {
                Size w = edges[f.edge++];
                if (graph.rows[w].parent != none)
                    continue;
                if (order[w] == none)
                    enter(w);
                else if (on[w])
                    low[v] = std::min(low[v], order[w]);
                continue;
            }
            if (low[v] == order[v]) {
                Size first = active.size() - 1;
                while (active[first] != v)
                    --first;
                bool self = std::find(edges.begin(), edges.end(), v) != edges.end();
                if (active.size() - first > 1 || self) {
                    ++groups;
                    std::printf("  garbage cycle (SCC):");
                    for (Size i = first; i < active.size(); ++i)
                        std::printf(" #%" PRIuPTR "", (std::uintptr_t)graph.rows[active[i]].block.id);
                    std::putchar('\n');
                }
                while (active.size() > first) {
                    on[active.back()] = 0;
                    active.pop_back();
                }
            }
            frames.pop_back();
            if (!frames.empty()) {
                Size p = frames.back().vertex;
                low[p] = std::min(low[p], low[v]);
            }
        }
    }
    return groups;
}
inline Summary take_snapshot(const std::jmp_buf &registers, Word stack_begin) {
    Guard guard;
    auto &s = state();
    Snapshot graph;
    graph.rows.reserve(s.blocks.size());
    for (const auto &entry : s.blocks)
        graph.rows.push_back({entry.first, entry.second, {}, none, nullptr});
    Vec<Size> queue;
    auto seed = [&](Word word, const char *kind) {
        Size i = graph.containing(word);
        if (i == none || graph.rows[i].parent != none)
            return;
        graph.rows[i].parent = i;
        graph.rows[i].root = kind;
        queue.push_back(i);
    };
    global_words([&](Word w) { seed(w, "global"); });
    Word reg = reinterpret_cast<Word>(&registers);
    scan_words(reg, reg + sizeof(registers), [&](Word w) { seed(w, "register"); });
    Word high = stack_top(stack_begin);
    if (!high) {
        std::fputs("[transparent] Stack bounds unavailable; no classification produced.\n", stderr);
        s.last.rows.clear();
        return {graph.rows.size(), 0, 0, 0, false};
    }
    scan_words(stack_begin, high, [&](Word w) { seed(w, "stack"); });
    // Inspect dead blocks as well: Tarjan needs the edges inside suspected garbage.
    for (auto &row : graph.rows) {
        scan_words(row.base, row.base + row.block.bytes, [&](Word word) {
            Size to = graph.containing(word);
            if (to != none)
                row.edges.push_back(to);
        });
    }
    for (Size cursor = 0; cursor < queue.size(); ++cursor) {
        Size v = queue[cursor];
        for (Size w : graph.rows[v].edges) {
            if (graph.rows[w].parent != none)
                continue;
            graph.rows[w].parent = v;
            queue.push_back(w);
        }
    }
    Summary result{graph.rows.size(), queue.size(), graph.rows.size() - queue.size(), 0, true};
    std::printf("[report] blocks=%" PRIuPTR " reachable=%" PRIuPTR " UNREACHABLE=%" PRIuPTR "\n",
                (std::uintptr_t)result.blocks, (std::uintptr_t)result.reachable,
                (std::uintptr_t)result.unreachable);
    for (const auto &row : graph.rows) {
        std::printf("  [%s]", row.block.program ? "program" : "startup/runtime");
        print_block(row.parent == none ? "UNREACHABLE" : "reachable", row.block);
    }
    result.cycles = cycles(graph);
    s.last = std::move(graph);
    return result;
}
} // namespace detail

inline void begin_user_allocations() {
    detail::Guard guard;
    detail::state();
    detail::in_main() = true;
}
inline void end_user_allocations() { detail::in_main() = false; }

// Attribute known library activity even when its code is linked into the executable.
class RuntimeScope {
    bool previous_ = detail::in_main();

  public:
    RuntimeScope() { detail::in_main() = false; }
    ~RuntimeScope() { detail::in_main() = previous_; }
    RuntimeScope(const RuntimeScope &) = delete;
    RuntimeScope &operator=(const RuntimeScope &) = delete;
};

// Keep register capture and the scanned stack boundary above all graph-building frames.
__attribute__((noinline)) inline Summary report() {
    std::jmp_buf registers{};
    setjmp(registers);
    return detail::take_snapshot(registers, reinterpret_cast<detail::Word>(&registers));
}
inline std::size_t allocation_id(const void *p) {
    if (!detail::state_ptr())
        return 0;
    const auto &blocks = detail::state_ptr()->blocks;
    auto addr = reinterpret_cast<detail::Word>(p);
    auto it = blocks.upper_bound(addr);
    if (it == blocks.begin())
        return 0;
    --it;
    return addr - it->first < std::max<std::size_t>(1, it->second.bytes) ? it->second.id : 0;
}
inline Status last_status(std::size_t id) {
    if (detail::state_ptr())
        for (const auto &row : detail::state_ptr()->last.rows)
            if (row.block.id == id)
                return row.parent == detail::none ? Status::unreachable : Status::reachable;
    return Status::absent;
}
inline void why_alive(const void *p) {
    auto *s = detail::state_ptr();
    const auto addr = reinterpret_cast<detail::Word>(p);
    auto i = s ? s->last.containing(addr) : detail::none;
    if (i == detail::none || allocation_id(p) != s->last.rows[i].block.id) {
        std::puts("[why_alive] no matching live allocation in the last snapshot");
        return;
    }
    const auto &rows = s->last.rows;
    std::printf("[why_alive] #%" PRIuPTR ": ", (std::uintptr_t)rows[i].block.id);
    if (rows[i].parent == detail::none) {
        std::puts("UNREACHABLE in last snapshot");
        return;
    }
    detail::Vec<std::size_t> path;
    while (rows[i].parent != i) {
        path.push_back(i);
        i = rows[i].parent;
    }
    std::printf("%s -> #%" PRIuPTR "", rows[i].root, (std::uintptr_t)rows[i].block.id);
    for (auto it = path.rbegin(); it != path.rend(); ++it)
        std::printf(" -> #%" PRIuPTR "", (std::uintptr_t)rows[*it].block.id);
    std::putchar('\n');
}
} // namespace gclab

// Strong, non-inline definitions are intentional. This header is the implementation TU. 
// overload the new operator
#define GCLAB_CALLER __builtin_extract_return_addr(__builtin_return_address(0))
void *operator new(std::size_t n) { return gclab::detail::allocate(n, 0, {}, GCLAB_CALLER); }
void *operator new[](std::size_t n) { return gclab::detail::allocate(n, 0, {}, GCLAB_CALLER); }
void *operator new(std::size_t n, const std::nothrow_t &) noexcept {
    try {
        return gclab::detail::allocate(n, 0, {}, GCLAB_CALLER);
    } catch (...) {
        return nullptr;
    }
}
void *operator new[](std::size_t n, const std::nothrow_t &) noexcept {
    try {
        return gclab::detail::allocate(n, 0, {}, GCLAB_CALLER);
    } catch (...) {
        return nullptr;
    }
}
void *operator new(std::size_t n, gclab::Site site) {
    return gclab::detail::allocate(n, 0, site, GCLAB_CALLER);
}
void *operator new[](std::size_t n, gclab::Site site) {
    return gclab::detail::allocate(n, 0, site, GCLAB_CALLER);
}

// overload the delete operator
void operator delete(void *p) noexcept { gclab::detail::release(p); }
void operator delete[](void *p) noexcept { gclab::detail::release(p); }
void operator delete(void *p, std::size_t) noexcept { gclab::detail::release(p); }
void operator delete[](void *p, std::size_t) noexcept { gclab::detail::release(p); }
void operator delete(void *p, const std::nothrow_t &) noexcept { gclab::detail::release(p); }
void operator delete[](void *p, const std::nothrow_t &) noexcept { gclab::detail::release(p); }
void operator delete(void *p, gclab::Site) noexcept { gclab::detail::release(p); }
void operator delete[](void *p, gclab::Site) noexcept { gclab::detail::release(p); }

#if defined(__cpp_aligned_new)
#define GCLAB_ALIGNED_NEW(OP)                                                                                \
    void *operator OP(std::size_t n, std::align_val_t a) {                                                   \
        return gclab::detail::allocate(n, std::size_t(a), {}, GCLAB_CALLER);                                 \
    }                                                                                                        \
    void *operator OP(std::size_t n, std::align_val_t a, const std::nothrow_t &) noexcept {                  \
        try {                                                                                                \
            return gclab::detail::allocate(n, std::size_t(a), {}, GCLAB_CALLER);                             \
        } catch (...) {                                                                                      \
            return nullptr;                                                                                  \
        }                                                                                                    \
    }                                                                                                        \
    void *operator OP(std::size_t n, std::align_val_t a, gclab::Site site) {                                 \
        return gclab::detail::allocate(n, std::size_t(a), site, GCLAB_CALLER);                               \
    }
GCLAB_ALIGNED_NEW(new)
GCLAB_ALIGNED_NEW(new[])
#undef GCLAB_ALIGNED_NEW
#define GCLAB_ALIGNED_DELETE(OP)                                                                             \
    void operator OP(void *p, std::align_val_t) noexcept { gclab::detail::release(p, true); }                \
    void operator OP(void *p, std::size_t, std::align_val_t) noexcept { gclab::detail::release(p, true); }   \
    void operator OP(void *p, std::align_val_t, const std::nothrow_t &) noexcept {                           \
        gclab::detail::release(p, true);                                                                     \
    }                                                                                                        \
    void operator OP(void *p, std::align_val_t, gclab::Site) noexcept { gclab::detail::release(p, true); }
GCLAB_ALIGNED_DELETE(delete)
GCLAB_ALIGNED_DELETE(delete[])
#undef GCLAB_ALIGNED_DELETE
#endif
#undef GCLAB_CALLER
#define GCLAB_NEW new (::gclab::Site{__FILE__, __LINE__})

// The supplied GNU-linker build intercepts the CRT's entry to main, after static initialization. and working
#ifdef GCLAB_WRAP_MAIN
extern "C" int __real_main(int, char **, char **);
extern "C" int __wrap_main(int argc, char **argv, char **envp) {
    gclab::begin_user_allocations();
    int code = __real_main(argc, argv, envp);
    gclab::end_user_allocations();
    return code;
}
#endif

