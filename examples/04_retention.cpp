#include "item.hpp"

// Expected: each root exclusively retains one object; both reach the shared leaf.
int main() {
    auto a = GC_NEW_NAMED("Editor", Item), b = GC_NEW_NAMED("Player", Item);
    auto leaf = GC_NEW_NAMED("Image", Item);
    a->next = leaf;
    b->next = leaf;
    leaf.reset();
    gc::report_retention(2);
    a.reset();
    b.reset();
    gc::collect();
}
