#include "heaplab.hpp"
#include <cassert>
#include <iostream>
using namespace heaplab;

struct Leaf : Object {
    int& deaths;
    explicit Leaf(int& count) : deaths(count) {}
    ~Leaf() override { ++deaths; }
    void trace(Visitor&) const override {}
};
struct Folder : Object {
    Member<Leaf> child;
    void trace(Visitor& v) const override { v.visit(child); }
};
int main() {
    int deaths = 0;
    Root<Folder> outlives_heap;
    {
        Heap heap(false);
        auto folder = heap.make<Folder>();
        auto leaf = heap.make<Leaf>(deaths);
        folder->child = Member<Leaf>(leaf);
        std::vector<Root<Leaf>> copies(128, leaf);
        copies.erase(copies.begin() + 42);
        auto s = heap.collect();
        assert(s.roots == 129 && s.live == 2 && s.edges == 1);
        leaf.reset();
        copies.clear();
        auto moved = std::move(folder);
        assert(!folder && moved);
        outlives_heap = std::move(moved);
        s = heap.collect(Order::bfs);
        assert(s.roots == 1 && s.live == 2 && deaths == 0);
        outlives_heap->child = Member<Leaf>();
        s = heap.collect();
        assert(s.freed == 1 && s.edges == 1 && deaths == 1);
        assert(heap.collect().freed == 0 && deaths == 1);
        Heap other(false);
        auto foreign = other.make<Leaf>(deaths);
        outlives_heap->child = Member<Leaf>(foreign);
        bool rejected = false;
        try { heap.collect(); } catch (const std::logic_error&) { rejected = true; }
        assert(rejected);
        outlives_heap->child = Member<Leaf>();
        assert(heap.collect().live == 1);
    }
    assert(!outlives_heap && deaths == 2);
    {
        Heap automatic(true, 2, 2);
        auto persistent = automatic.make<Leaf>(deaths);
        for (int i = 0; i < 20; ++i) automatic.make<Leaf>(deaths);
        auto s = automatic.collect();
        assert(s.live == 1 && automatic.peak() == 2 && automatic.cycles() == 20);
        assert(deaths == 22);
    }
    assert(deaths == 23);
    std::cout << "Library lifetime and threshold checks passed.\n";
}
