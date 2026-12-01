#include "item.hpp"

// Expected: possible missing member_ptr in trace(). Restore the field before collecting.
struct Incomplete : gc::GCObject {
    gc::member_ptr<Item> omitted;
    void trace(gc::Visitor &) const override {}
};
int main() {
    auto parent = GC_NEW(Incomplete);
    auto leaf = GC_NEW(Item);
    parent->omitted = leaf;
    if (gc::verify() != 1)
        return 1;
    parent->omitted.reset();
    parent.reset();
    leaf.reset();
    gc::collect();
}
