/*
Graph: head -> node 2 -> ... -> node 1,000,000. Only head remains rooted during marking.
EXPECTED output:
ACTUAL DFS_live=1000000 DFS_peak=1 BFS_live=1000000 BFS_peak=1 freed=1000000
PASS
*/
#include <gclab/gclab.hpp>
#include <iostream>
#include <utility>

struct Node : gc::GCObject {
    gc::member_ptr<Node> next;
    void trace(gc::Visitor& v) const override { v.visit(next); }
};

int main() {
    constexpr gc::Size length = 1000000;
    gc::set_log_level(gc::LogLevel::quiet);
    gc::configure(64, 2, false);  // Measure the two explicit traversals.
    auto head = GC_NEW(Node);
    auto tail = head;
    for (gc::Size i = 1; i < length; ++i) {
        auto child = GC_NEW(Node);
        tail->next = child;
        tail = std::move(child);
    }
    tail.reset();
    gc::set_strategy(gc::Strategy::DFS);
    const auto dfs = gc::collect();
    gc::set_strategy(gc::Strategy::BFS);
    const auto bfs = gc::collect();
    head.reset();
    const auto sweep = gc::collect();
    std::cout << "ACTUAL DFS_live=" << dfs.live << " DFS_peak=" << dfs.peak_worklist
              << " BFS_live=" << bfs.live << " BFS_peak=" << bfs.peak_worklist
              << " freed=" << sweep.freed << '\n';
    const bool pass = dfs.live == length && bfs.live == length && dfs.peak_worklist == 1
                      && bfs.peak_worklist == 1 && sweep.freed == length && sweep.live == 0;
    std::cout << (pass ? "PASS\n" : "FAIL\n");
    return pass ? 0 : 1;
}
