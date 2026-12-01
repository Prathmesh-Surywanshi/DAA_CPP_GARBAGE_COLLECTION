#include "item.hpp"

// Expected: observer after sweep: null.
int main() {
    auto object = GC_NEW(Item);
    gc::weak_gc_ptr<Item> observer(object);
    object.reset();
    gc::collect();
    std::cout << "observer after sweep: " << (observer ? "present" : "null") << "\n";
}
