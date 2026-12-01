#include "item.hpp"

// Expected with tracking enabled: Cold is idle; Hot was just accessed.
int main() {
    auto cold = GC_NEW_NAMED("Cold", Item), hot = GC_NEW_NAMED("Hot", Item);
    gc::collect();
    gc::collect();
    hot->next.reset();
    gc::report_idle(2);
    cold.reset();
    hot.reset();
    gc::collect();
}
