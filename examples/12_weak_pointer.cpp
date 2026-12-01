/*
Graph: one owner -> Ticket, and a weak observer of Ticket. Drop the owner, then sweep.
EXPECTED output:
ACTUAL weak_while_rooted=present weak_before_sweep=present weak_after_sweep=null freed=1
PASS
*/
#include <gclab/gclab.hpp>
#include <iostream>

struct Ticket : gc::GCObject {
    void trace(gc::Visitor&) const override {}
};

int main() {
    gc::set_log_level(gc::LogLevel::quiet);
    auto owner = GC_NEW(Ticket);
    gc::weak_gc_ptr<Ticket> weak(owner);
    const auto first = gc::collect();
    const bool rooted = bool(weak);
    owner.reset();
    const bool before = bool(weak);
    const auto last = gc::collect();
    const bool after = bool(weak);
    auto state = [](bool present) { return present ? "present" : "null"; };
    std::cout << "ACTUAL weak_while_rooted=" << state(rooted) << " weak_before_sweep=" << state(before)
              << " weak_after_sweep=" << state(after) << " freed=" << last.freed << '\n';
    const bool pass = first.live == 1 && rooted && before && !after && last.freed == 1 && last.live == 0;
    std::cout << (pass ? "PASS\n" : "FAIL\n");
    return pass ? 0 : 1;
}
