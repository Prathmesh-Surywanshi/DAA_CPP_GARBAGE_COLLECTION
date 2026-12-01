#include "item.hpp"

// Expected: TwinA and TwinB form one garbage cycle.
int main() {
    auto a = GC_NEW_NAMED("TwinA", Item), b = GC_NEW_NAMED("TwinB", Item);
    a->next = b;
    b->next = a;
    a.reset();
    b.reset();
    gc::analyze();
    gc::collect();
}
