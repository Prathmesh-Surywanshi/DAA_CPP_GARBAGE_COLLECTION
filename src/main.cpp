#include "heaplab.hpp"
#include <iomanip>
#include <iostream>
#include <string>

using namespace heaplab;
namespace {
struct Node : Object {
    std::vector<Member<Node>> links;
    void trace(Visitor& visitor) const override {
        for (const auto& link : links) visitor.visit(link);
    }
};
void link(const Root<Node>& from, const Root<Node>& to) { from->links.emplace_back(to); }
void stats_json(const Stats& s) {
    std::cout << "{\"before\":" << s.before << ",\"roots\":" << s.roots
              << ",\"live\":" << s.live << ",\"freed\":" << s.freed
              << ",\"edges\":" << s.edges << ",\"frontier\":" << s.frontier
              << ",\"micros\":" << s.micros << "}";
}
int read_int(int low, int high) {
    int value;
    if (!(std::cin >> value) || value < low || value > high)
        throw std::invalid_argument("Graph value is missing or out of range");
    return value;
}
void replay(Order order) {
    // Wire format: N R E, followed by R root IDs and E source/target pairs.
    int n = read_int(0, 64), r = read_int(0, n), e = read_int(0, 4096);
    Heap heap(false);
    std::vector<Root<Node>> handles(n);
    for (auto& h : handles) h = heap.make<Node>();
    std::vector<bool> rooted(n);
    for (int i = 0; i < r; ++i) {
        auto index = read_int(1, n) - 1;
        if (rooted[index]) throw std::invalid_argument("Duplicate root");
        rooted[index] = true;
    }
    for (int i = 0; i < e; ++i) {
        auto from = read_int(1, n) - 1;
        auto to = read_int(1, n) - 1;
        link(handles[from], handles[to]);
    }
    for (int i = 0; i < n; ++i) if (!rooted[i]) handles[i].reset();
    std::vector<Event> events;
    auto stats = heap.collect(order, &events);
    std::cout << "{\"stats\":";
    stats_json(stats);
    std::cout << ",\"events\":[";
    bool comma = false;
    for (const auto& event : events) {
        if (comma) std::cout << ',';
        comma = true;
        std::cout << "[\"" << event.kind << "\"," << event.from << ','
                  << event.to << ',' << int(event.discovered) << ']';
    }
    std::cout << "]}\n";
}
Stats chain(std::size_t count) {
    Heap heap(false);
    auto head = heap.make<Node>(), tail = head;
    for (std::size_t i = 1; i < count; ++i) {
        auto next = heap.make<Node>();
        link(tail, next);
        tail = std::move(next);
    }
    tail.reset();
    return heap.collect();
}
Stats tree(std::size_t count, Order order) {
    Heap heap(false);
    std::vector<Root<Node>> nodes;
    nodes.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        nodes.push_back(heap.make<Node>());
        if (i) link(nodes[(i - 1) / 2], nodes[i]);
    }
    nodes.resize(1);
    return heap.collect(order);
}
struct Counted { std::shared_ptr<Counted> next; };
void compare_cycle() {
    auto a = std::make_shared<Counted>(), b = std::make_shared<Counted>();
    std::weak_ptr<Counted> wa = a, wb = b;
    a->next = b; b->next = a;
    a.reset(); b.reset();
    int retained = int(!wa.expired()) + int(!wb.expired());
    // Break the experimental strong cycle after observing it.
    wa.lock()->next.reset();
    Heap heap(false);
    auto x = heap.make<Node>(), y = heap.make<Node>();
    link(x, y); link(y, x);
    x.reset(); y.reset();
    auto s = heap.collect();
    std::cout << "{\"sharedRetained\":" << retained << ",\"gcRetained\":" << s.live
              << ",\"gcFreed\":" << s.freed << "}";
}
void benchmark() {
    std::cout << "{\"chains\":[";
    bool comma = false;
    for (std::size_t n : {1000u, 10000u, 100000u}) {
        std::vector<Stats> samples;
        for (int i = 0; i < 5; ++i) samples.push_back(chain(n));
        std::sort(samples.begin(), samples.end(), [](const Stats& a, const Stats& b) {
            return a.micros < b.micros;
        });
        if (comma) std::cout << ',';
        stats_json(samples[2]);
        comma = true;
    }
    std::cout << "],\"tree\":{\"dfs\":";
    stats_json(tree(4095, Order::dfs));
    std::cout << ",\"bfs\":";
    stats_json(tree(4095, Order::bfs));
    std::cout << "},\"thresholds\":[";
    for (int k : {2, 4, 8}) {
        Heap heap(true, 64, k);
        std::vector<Root<Node>> stable;
        for (int i = 0; i < 256; ++i) stable.push_back(heap.make<Node>());
        for (int i = 0; i < 25000; ++i) heap.make<Node>();
        heap.collect();
        if (k > 2) std::cout << ',';
        std::cout << "{\"factor\":" << k << ",\"peak\":" << heap.peak()
                  << ",\"cycles\":" << heap.cycles() << ",\"micros\":" << heap.total_micros() << "}";
    }
    std::cout << "],\"cycle\":";
    compare_cycle();
    std::cout << "}\n";
}
}
int main(int argc, char** argv) {
    std::cout << std::fixed << std::setprecision(3);
    try {
        std::string command = argc >= 2 ? argv[1] : "";
        if (argc == 3 && command == "trace") {
            std::string order = argv[2];
            if (order != "dfs" && order != "bfs") throw std::invalid_argument("Use dfs or bfs");
            replay(order == "dfs" ? Order::dfs : Order::bfs);
        } else if (argc == 2 && command == "bench") benchmark();
        else if (argc == 2 && command == "deep") { stats_json(chain(1000000)); std::cout << '\n'; }
        else { std::cerr << "Usage: heaplab trace dfs|bfs < graph.txt | bench | deep\n"; return 2; }
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
