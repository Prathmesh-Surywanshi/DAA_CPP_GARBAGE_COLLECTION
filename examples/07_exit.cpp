#include "item.hpp"

// Expected: one OUTSTANDING object at exit, followed by automatic teardown.
int main() {
    auto value = GC_NEW_NAMED("Last allocation", Item);
    gc::report_heap();
    // Let the local root leave scope without a final collection.
}
