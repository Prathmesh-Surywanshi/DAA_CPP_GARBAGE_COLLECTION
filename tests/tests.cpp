#include <gclab/gclab.hpp>
#include <queue>
#include <random>

#define CHECK(expr)                                                                                          \
    do {                                                                                                     \
        if (!(expr))                                                                                         \
            throw std::runtime_error(std::string(__func__) + " line " + std::to_string(__LINE__) +           \
                                     ": " #expr);                                                            \
    } while (false)
using gc::Size;

struct Node : gc::GCObject {
    std::vector<gc::member_ptr<Node>> edges;
    void trace(gc::Visitor &v) const override {
        for (const auto &e : edges)
            v.visit(e);
    }
};
struct Link : gc::GCObject {
    gc::member_ptr<Link> next;
    void trace(gc::Visitor &v) const override { v.visit(next); }
};
struct Aligned final : gc::GCObject {
    alignas(64) int value;
    explicit Aligned(int n) : value(n) {}
    void trace(gc::Visitor &) const override {}
};

void cycles_and_paths() {
    auto a = GC_NEW_NAMED("Draft", Node), b = GC_NEW_NAMED("Undo", Node);
    auto a_id = a.get()->id(), b_id = b.get()->id();
    gc::weak_gc_ptr<Node> observer(b);
    a->edges.push_back(b);
    b->edges.push_back(a);
    b.reset();
    CHECK(gc::collect().live == 2);
    std::ostringstream report;
    gc::why_alive(observer, report);
    CHECK(report.str().find("root Draft#" + std::to_string(a_id) + " -> Undo#" + std::to_string(b_id)) !=
          std::string::npos);
    a.reset();
    std::vector<Size> expected{a_id, b_id};
    CHECK(gc::analyze(report) == expected);
    CHECK(report.str().find("garbage cycle: Draft#" + std::to_string(a_id) + " <-> Undo#" +
                            std::to_string(b_id)) != std::string::npos);
    CHECK(observer && gc::collect().freed == 2);
    CHECK(!observer && gc::collect().freed == 0);

    auto self = GC_NEW(Link);
    self->next = self;
    self.reset();
    CHECK(gc::analyze(report).size() == 1);
    CHECK(report.str().find("(self-loop)") != std::string::npos);
    CHECK(gc::collect().freed == 1);
}

void diamond_and_retention() {
    auto root = GC_NEW_NAMED("Session", Node), left = GC_NEW_NAMED("Left", Node);
    auto right = GC_NEW_NAMED("Right", Node), end = GC_NEW_NAMED("Cache", Node);
    const auto root_name = "Session#" + std::to_string(root.get()->id());
    const auto end_name = "Cache#" + std::to_string(end.get()->id());
    root->edges = {left, right};
    left->edges = {end};
    right->edges = {end};
    gc::weak_gc_ptr<Node> observer(end);
    end.reset();
    left.reset();
    right.reset();
    CHECK(gc::collect().live == 4);
    std::ostringstream path;
    gc::why_alive(observer, path);
    CHECK(path.str().find(" -> Left#") != std::string::npos);
    root->edges.push_back(root->edges[0]->edges[0]);
    path.str("");
    gc::why_alive(observer, path);
    CHECK(path.str().find("root " + root_name + " -> " + end_name + "\n") != std::string::npos);
    std::ostringstream report;
    gc::report_retention(10, report);
    CHECK(report.str().find(root_name + ": 4 objects") != std::string::npos);
    auto copy = root;
    auto moved = std::move(copy);
    CHECK(!copy && moved);
    report.str("");
    gc::report_retention(10, report);
    CHECK(report.str().find(root_name + ": 0 objects") != std::string::npos);
    root.reset();
    moved.reset();
    CHECK(gc::collect().freed == 4);
}

struct Final : gc::GCObject {
    ~Final() override { std::cout << "finalizer\n"; }
    void trace(gc::Visitor &) const override {}
};
void scc_boundary_and_shared_tail() {
    auto a = GC_NEW_NAMED("A", Node), b = GC_NEW_NAMED("B", Node), c = GC_NEW_NAMED("C", Node);
    auto tail = GC_NEW_NAMED("Tail", Node), live = GC_NEW_NAMED("Live", Node);
    a->edges = {b};
    b->edges = {a, c};
    c->edges = {b, tail, live};
    a.reset();
    b.reset();
    c.reset();
    tail.reset();
    std::ostringstream out;
    CHECK(gc::analyze(out).size() == 4);
    auto report = out.str();
    auto pos = report.find("garbage cycle:");
    CHECK(pos != std::string::npos);
    auto group = report.substr(pos);
    CHECK(group.find("A#") != std::string::npos && group.find("B#") != std::string::npos &&
          group.find("C#") != std::string::npos && group.find("Tail#") == std::string::npos &&
          group.find("Live#") == std::string::npos);
    CHECK(gc::collect().freed == 4);
    auto other = GC_NEW_NAMED("Other", Node), shared = GC_NEW(Node), child = GC_NEW(Node);
    live->edges = {shared};
    other->edges = {shared};
    shared->edges = {child};
    shared.reset();
    child.reset();
    out.str("");
    gc::report_retention(2, out);
    auto line = ": 1 objects, " + std::to_string(sizeof(Node)) + " B";
    auto first = out.str().find(line);
    CHECK(first != std::string::npos && out.str().find(line, first + 1) != std::string::npos);
    live.reset();
    other.reset();
    CHECK(gc::collect().freed == 4);
}
struct Missing : gc::GCObject {
    gc::member_ptr<Link> shown, omitted;
    void trace(gc::Visitor &v) const override { v.visit(shown); }
};
void lifetime_and_debug() {
    GC_NEW(Final);
    GC_NEW(Final);
    std::ostringstream log;
    gc::set_log_level(gc::LogLevel::trace);
    auto *old = std::cout.rdbuf(log.rdbuf());
    auto c = gc::collect();
    std::cout.rdbuf(old);
    gc::set_log_level(gc::LogLevel::quiet);
    CHECK(c.freed == 2 && log.str().find("finalizer\nfinalizer\n[GC] free") != std::string::npos);
    auto missing = GC_NEW(Missing);
    auto child = GC_NEW(Link);
    missing->shown = child;
    missing->omitted = child;
    CHECK(gc::verify(log) == 1);
    CHECK(log.str().find("possible missing member_ptr in trace()") != std::string::npos);
    missing->omitted.reset();
    CHECK(gc::verify(log) == 0);
    auto aligned = GC_NEW_NAMED("aligned", Aligned, 42);
    CHECK(aligned->value == 42 && reinterpret_cast<std::uintptr_t>(aligned.get()) % 64 == 0);
    aligned.reset();
    child.reset();
    missing.reset();
    CHECK(gc::collect().freed == 3);
}

void threshold_and_reports() {
    gc::configure(2, 2);
    auto root = GC_NEW_NAMED("idle", Link);
    gc::weak_gc_ptr<Link> weak(root);
    GC_NEW(Link);
    auto cycle = gc::detail::heap().log.size();
    auto fresh = GC_NEW(Link);
    CHECK(gc::detail::heap().log.size() == cycle + 1);
    CHECK(gc::detail::heap().log.back().freed == 1);
    const auto &report = gc::detail::heap().log.back();
    CHECK(report.threshold == 2 && report.live_bytes == sizeof(Link));
    std::ostringstream text;
    gc::report_idle(1, text);
#if GCLAB_TRACK_IDLE
    CHECK(text.str().find("IDLE idle#") != std::string::npos);
    weak->next.reset();
    text.str("");
    gc::report_idle(1, text);
    CHECK(text.str().find("IDLE idle#") == std::string::npos);
#else
    CHECK(text.str().find("disabled") != std::string::npos);
#endif
    gc::report_sites(100, text);
    gc::report_heap(text);
    CHECK(text.str().find("outstanding:freed") != std::string::npos &&
          text.str().find("ALIVE") != std::string::npos);
    root.reset();
    fresh.reset();
    CHECK(gc::collect().live == 0);
    gc::configure(64, 2, false);
}

struct Throws : gc::GCObject {
    bool fail = true;
    void trace(gc::Visitor &) const override {
        if (fail)
            throw std::runtime_error("trace failed");
    }
};
void exception_recovery() {
    auto root = gc::gc_new<Throws>();
    bool caught = false;
    try {
        gc::collect();
    } catch (const std::runtime_error &) {
        caught = true;
    }
    CHECK(caught);
    root->fail = false;
    CHECK(gc::collect().live == 1);
    root.reset();
    CHECK(gc::collect().freed == 1);
}

// Independent BFS over integer IDs. It knows nothing about GC pointers or trace().
std::vector<bool> oracle(const std::vector<std::vector<int>> &edges, const std::vector<bool> &roots) {
    auto reached = roots;
    std::queue<int> queue;
    for (Size i = 0; i < roots.size(); ++i)
        if (roots[i])
            queue.push(static_cast<int>(i));
    while (!queue.empty()) {
        int i = queue.front();
        queue.pop();
        for (int j : edges[i])
            if (!reached[j]) {
                reached[j] = true;
                queue.push(j);
            }
    }
    return reached;
}
void randomized() {
    for (unsigned seed = 0; seed < 1000; ++seed) {
        std::mt19937 rng(seed);
        Size n = 1 + rng() % 32;
        std::vector<std::vector<int>> edges(n);
        std::vector<bool> roots(n);
        for (Size i = 0; i < n; ++i) {
            roots[i] = (rng() % 5 == 0);
            for (unsigned k = rng() % 5; k > 0; --k)
                edges[i].push_back(static_cast<int>(rng() % n));
        }
        const auto live = oracle(edges, roots);
        for (auto order : {gc::Strategy::DFS, gc::Strategy::BFS}) {
            gc::set_strategy(order);
            std::vector<gc::gc_ptr<Node>> handles;
            std::vector<gc::weak_gc_ptr<Node>> observers;
            std::vector<Size> expected;
            for (Size i = 0; i < n; ++i) {
                handles.push_back(GC_NEW(Node));
                observers.emplace_back(handles.back());
                if (!live[i])
                    expected.push_back(handles.back().get()->id());
            }
            for (Size i = 0; i < n; ++i)
                for (int j : edges[i])
                    handles[i]->edges.push_back(handles[j]);
            for (Size i = 0; i < n; ++i)
                if (!roots[i])
                    handles[i].reset();
            std::ostringstream sink;
            CHECK(gc::analyze(sink) == expected);
            auto c = gc::collect();
            CHECK(c.freed == expected.size() && c.live == n - expected.size());
            for (Size i = 0; i < n; ++i)
                CHECK(bool(observers[i]) == live[i]);
            handles.clear();
            CHECK(gc::collect().live == 0);
        }
    }
}
void deep_chain() {
    const Size n = 1000000;
    auto head = GC_NEW(Link), tail = head;
    for (Size i = 1; i < n; ++i) {
        auto next = GC_NEW(Link);
        tail->next = next;
        tail = std::move(next);
    }
    tail.reset();
    for (auto order : {gc::Strategy::DFS, gc::Strategy::BFS}) {
        gc::set_strategy(order);
        auto c = gc::collect();
        CHECK(c.live == n && c.peak_worklist == 1);
    }
    head.reset();
    CHECK(gc::collect().freed == n);
}
int main() {
    try {
        gc::set_log_level(gc::LogLevel::quiet);
        gc::configure(64, 2, false);
        cycles_and_paths();
        std::cout << "PASS detached/rooted cycle, self-loop, weak observer and dry run\n";
        diamond_and_retention();
        scc_boundary_and_shared_tail();
        std::cout << "PASS diamond, shortest path, SCC boundaries, root copy/move and exclusive retention\n";
        lifetime_and_debug();
        std::cout << "PASS two-pass finalization, field verifier and aligned allocation\n";
        threshold_and_reports();
        exception_recovery();
        std::cout << "PASS threshold, reports, idle tracking and trace exception recovery\n";
        randomized();
        std::cout << "PASS independent BFS oracle: 1000 seeds x DFS/BFS = 2000 exact sets\n";
        deep_chain();
        std::cout << "PASS 1000000-node chain: DFS/BFS peak 1, 1000000 reclaimed\n";
    } catch (const std::exception &e) {
        std::cerr << "FAIL " << e.what() << "\n";
        return 1;
    }
}
