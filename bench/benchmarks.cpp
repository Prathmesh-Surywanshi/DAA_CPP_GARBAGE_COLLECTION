#include <gclab/gclab.hpp>
#include <cmath>
using gc::Size;
using Clock = std::chrono::steady_clock;
struct Node : gc::GCObject {
    gc::member_ptr<Node> a, b;
    void trace(gc::Visitor &v) const override {
        v.visit(a);
        v.visit(b);
    }
};
struct Shared {
    std::shared_ptr<Shared> a, b;
};
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
}
struct Row {
    std::string family, mode;
    Size n, peak, collections, retained;
    double us;
};
void pairs(std::vector<Row> &rows, bool cyclic) {
    const Size pairs = 10000;
    std::string kind = cyclic ? "cyclic pairs" : "acyclic pairs";
    std::vector<std::weak_ptr<Shared>> weak;
    weak.reserve(2 * pairs);
    auto start = Clock::now();
    for (Size i = 0; i < pairs; ++i) {
        auto a = std::make_shared<Shared>(), b = std::make_shared<Shared>();
        a->a = b;
        if (cyclic)
            b->a = a;
        weak.push_back(a);
        weak.push_back(b);
    }
    double us = elapsed(start);
    Size retained = 0;
    for (const auto &p : weak)
        if (!p.expired())
            ++retained;
    rows.push_back({kind, "shared_ptr", 2 * pairs, 0, 0, retained, us});
    if (cyclic)
        for (Size i = 0; i < weak.size(); i += 2)
            weak[i].lock()->a.reset();

    std::vector<gc::weak_gc_ptr<Node>> observed;
    observed.reserve(2 * pairs);
    gc::configure(64, 2, false);
    start = Clock::now();
    for (Size i = 0; i < pairs; ++i) {
        auto a = GC_NEW(Node), b = GC_NEW(Node);
        a->a = b;
        if (cyclic)
            b->a = a;
        observed.emplace_back(a);
        observed.emplace_back(b);
    }
    auto run = gc::collect();
    us = elapsed(start);
    retained = 0;
    for (const auto &p : observed)
        if (p)
            ++retained;
    rows.push_back({kind, "GCLab", 2 * pairs, 0, 1, retained, us});
    if (run.freed != 2 * pairs)
        throw std::runtime_error("Pair benchmark invariant");
}
void chain(std::vector<Row> &rows, Size n) {
    auto root = GC_NEW(Node), tail = root;
    for (Size i = 1; i < n; ++i) {
        auto child = GC_NEW(Node);
        tail->a = child;
        tail = std::move(child);
    }
    tail.reset();
    gc::set_strategy(gc::Strategy::DFS);
    // Batch short pauses to reduce clock quantization on older MinGW.
    const Size repetitions = std::max<Size>(10, 2000000 / n);
    auto start = Clock::now();
    gc::Collection last;
    for (Size i = 0; i < repetitions; ++i)
        last = gc::collect();
    rows.push_back(
        {"chain", "DFS", n, last.peak_worklist, repetitions, last.live, elapsed(start) / repetitions});
    root.reset();
    gc::collect();
}
void tree(std::vector<Row> &rows) {
    const Size n = 4095;
    std::vector<gc::gc_ptr<Node>> nodes;
    for (Size i = 0; i < n; ++i) {
        nodes.push_back(GC_NEW(Node));
        if (i) {
            auto &parent = nodes[(i - 1) / 2];
            (i % 2 ? parent->a : parent->b) = nodes[i];
        }
    }
    nodes.resize(1);
    for (auto order : {gc::Strategy::DFS, gc::Strategy::BFS}) {
        gc::set_strategy(order);
        auto start = Clock::now();
        gc::Collection last;
        for (int i = 0; i < 100; ++i)
            last = gc::collect();
        rows.push_back({"binary tree", order == gc::Strategy::DFS ? "DFS" : "BFS", n, last.peak_worklist, 100,
                        last.live, elapsed(start) / 100});
    }
    nodes.clear();
    gc::collect();
}
void threshold(std::vector<Row> &rows, Size k) {
    gc::set_strategy(gc::Strategy::DFS);
    gc::configure(64, k);
    auto before = gc::totals();
    std::vector<gc::gc_ptr<Node>> stable;
    auto start = Clock::now();
    for (Size i = 0; i < 256; ++i)
        stable.push_back(GC_NEW(Node));
    Size peak = gc::totals().bytes;
    for (Size i = 0; i < 100000; ++i) {
        GC_NEW(Node);
        peak = std::max(peak, gc::totals().bytes);
    }
    auto last = gc::collect();
    rows.push_back({"threshold", "k=" + std::to_string(k), 100256, peak,
                    gc::totals().collections - before.collections, last.live, elapsed(start)});
    stable.clear();
    gc::collect();
    gc::configure(64, 2, false);
}
void plot_thresholds(const std::vector<Row> &rows) {
    std::vector<Row> series;
    for (const auto &r : rows)
        if (r.family == "threshold")
            series.push_back(r);
    const Size width = 40, height = 5;
    double maximum = 0;
    Size max_bytes = 0;
    for (const auto &r : series) {
        maximum = std::max(maximum, r.us);
        max_bytes = std::max(max_bytes, r.peak);
    }
    std::vector<std::string> grid(height + 1, std::string(width + 1, ' '));
    for (const auto &r : series) {
        Size x = width * r.peak / max_bytes;
        Size y = maximum ? static_cast<Size>(std::lround(height * r.us / maximum)) : 0;
        grid[height - y][x] = r.mode.back();
    }
    std::cout << "\nThreshold plot: y = workload time (us), x = peak managed payload (bytes)\n";
    for (Size i = 0; i <= height; ++i)
        std::cout << std::setw(10) << maximum * (height - i) / height << " |" << grid[i] << "\n";
    std::cout << "           +" << std::string(width + 1, '-') << "\n            0" << std::setw(width)
              << max_bytes << "\n"
              << "Point labels are the growth factors k.\n";
}
int main() {
    gc::set_log_level(gc::LogLevel::quiet);
    gc::configure(64, 2, false);
    std::vector<Row> rows;
    pairs(rows, false);
    pairs(rows, true);
    for (Size n : {1000u, 10000u, 100000u})
        chain(rows, n);
    tree(rows);
    for (Size k : {2u, 4u, 8u})
        threshold(rows, k);
    std::ofstream csv("benchmarks.csv");
    csv.exceptions(std::ios::badbit | std::ios::failbit);
    csv << "workload,mode,objects,peak_worklist,peak_payload_bytes,collections,survivors,time_us\n";
    std::cout << std::fixed << std::setprecision(2)
              << "workload        mode        objects   worklist   peak_bytes   collects   survivors       "
                 "time_us\n";
    for (const auto &r : rows) {
        bool bytes = r.family == "threshold", work = r.family == "chain" || r.family == "binary tree";
        auto frontier = work ? std::to_string(r.peak) : "-", memory = bytes ? std::to_string(r.peak) : "-";
        std::cout << std::left << std::setw(16) << r.family << std::setw(11) << r.mode << std::right
                  << std::setw(8) << r.n << std::setw(11) << frontier << std::setw(13) << memory
                  << std::setw(11) << r.collections << std::setw(12) << r.retained << std::setw(14) << r.us
                  << "\n";
        csv << r.family << ',' << r.mode << ',' << r.n << ',' << (work ? frontier : "") << ','
            << (bytes ? memory : "") << ',' << r.collections << ',' << r.retained << ',' << std::fixed
            << std::setprecision(2) << r.us << "\n";
    }
    csv.close();
    plot_thresholds(rows);
}
