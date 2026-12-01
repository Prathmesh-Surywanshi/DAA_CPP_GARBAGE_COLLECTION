#include <gclab/gclab.hpp>
#include <iostream>
#include <vector>

struct Item : gc::GCObject {
    std::vector<gc::member_ptr<Item>> links;
    void trace(gc::Visitor &visitor) const override {
        for (const auto &child : links)
            visitor.visit(child);
    }
};

int main() {
    gc::configure(64, 2);
    auto session = GC_NEW_NAMED("Session", Item);
    auto doc = GC_NEW_NAMED("Doc", Item);
    auto cache = GC_NEW_NAMED("Cache", Item);
    session->links.push_back(doc);
    doc->links.push_back(cache);
    gc::weak_gc_ptr<Item> cache_observer(cache);
    doc.reset();
    cache.reset();

    auto draft = GC_NEW_NAMED("Draft", Item);
    auto undo = GC_NEW_NAMED("Undo", Item);
    draft->links.push_back(undo);
    undo->links.push_back(draft);
    undo.reset();
    std::cout << "\nBefore dropping Draft's root\n";
    gc::analyze();
    gc::why_alive(cache_observer);

    const std::vector<gc::Size> expected_garbage{draft.get()->id(), draft->links[0].get()->id()};
    draft.reset(); // Edit this line to keep the cycle rooted and compare the report.
    std::cout << "\nAfter dropping Draft's root\n";
    gc::report_heap();
    if (gc::analyze() != expected_garbage) {
        std::cerr << "Unexpected garbage set. Recheck the prediction for your edited graph.\n";
        return 1;
    }
    gc::report_retention();
    gc::export_dot("heap.dot");
    gc::collect();
    gc::report_idle(1);
    gc::report_sites();
    session.reset();
    gc::collect();
    gc::export_csv("collections.csv");
}
