/*
Graph: a global cache root -> Cache -> Entry. The request ends, but the cache still owns both.
EXPECTED output:
ACTUAL [GC] why_alive Entry#2: root Cache#1 -> Entry#2
ACTUAL retained_after_request=2 freed_after_cache_reset=2
PASS
*/
#include <gclab/gclab.hpp>
#include <iostream>
#include <sstream>

struct Item : gc::GCObject {
    gc::member_ptr<Item> entry;
    void trace(gc::Visitor& v) const override { v.visit(entry); }
};
gc::gc_ptr<Item> cache;

gc::weak_gc_ptr<Item> finish_request() {
    cache = GC_NEW_NAMED("Cache", Item);
    auto entry = GC_NEW_NAMED("Entry", Item);
    cache->entry = entry;
    return gc::weak_gc_ptr<Item>(entry);
}

int main() {
    gc::set_log_level(gc::LogLevel::quiet);
    auto observer = finish_request();
    const auto retained = gc::collect();
    std::ostringstream path;
    gc::why_alive(observer, path);
    cache.reset();
    const auto sweep = gc::collect();

    std::cout << "ACTUAL " << path.str()
              << "ACTUAL retained_after_request=" << retained.live
              << " freed_after_cache_reset=" << sweep.freed << '\n';
    const bool pass = path.str() == "[GC] why_alive Entry#2: root Cache#1 -> Entry#2\n"
                      && retained.live == 2 && sweep.freed == 2 && sweep.live == 0 && !observer;
    std::cout << (pass ? "PASS\n" : "FAIL\n");
    return pass ? 0 : 1;
}
