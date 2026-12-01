/*
Graph: one permanent root and ten successive temporary leaves. Minimum threshold 4, growth factor 2.
EXPECTED output:
ACTUAL automatic_sweeps_before_temp=4,7,10 objects_before_cleanup=2 cleanup_freed=2
PASS
*/
#include <gclab/gclab.hpp>
#include <iostream>
#include <vector>

struct Leaf : gc::GCObject {
    void trace(gc::Visitor&) const override {}
};

int main() {
    gc::set_log_level(gc::LogLevel::quiet);
    gc::configure(4, 2, true);
    auto permanent = GC_NEW(Leaf);
    std::vector<int> trigger_points;
    for (int i = 1; i <= 10; ++i) {
        const auto before = gc::totals().collections;
        auto temporary = GC_NEW(Leaf);
        if (gc::totals().collections > before)
            trigger_points.push_back(i);
    }
    const auto before_cleanup = gc::totals();
    permanent.reset();
    const auto cleanup = gc::collect();
    std::cout << "ACTUAL automatic_sweeps_before_temp=";
    for (std::size_t i = 0; i < trigger_points.size(); ++i)
        std::cout << (i ? "," : "") << trigger_points[i];
    std::cout << " objects_before_cleanup=" << before_cleanup.objects
              << " cleanup_freed=" << cleanup.freed << '\n';
    const std::vector<int> expected{4, 7, 10};
    const bool pass = trigger_points == expected && before_cleanup.collections == 3
                      && before_cleanup.objects == 2 && cleanup.freed == 2 && cleanup.live == 0;
    std::cout << (pass ? "PASS\n" : "FAIL\n");
    return pass ? 0 : 1;
}
