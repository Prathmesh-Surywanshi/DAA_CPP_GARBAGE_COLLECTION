#include <gclab/gclab.hpp>
#include <iostream>

// Rename Node and replace value with your own data. Visit each strong member field.
struct Node : public gc::GCObject {
    int value;
    gc::member_ptr<Node> next;
    explicit Node(int initial) : value(initial) {}
    void trace(gc::Visitor& visitor) const override { visitor.visit(next); }
};

int main() {
    gc::set_log_level(gc::LogLevel::quiet);
    gc::gc_ptr<Node> head = GC_NEW_NAMED("Head", Node, 10);
    gc::gc_ptr<Node> tail = GC_NEW_NAMED("Tail", Node, 20);
    head->next = tail;
    gc::weak_gc_ptr<Node> observer(tail);
    tail.reset();  // Head is now the only external owner.

    std::cout << "List: " << head->value << " -> " << head->next->value << '\n';
    gc::analyze();
    gc::why_alive(observer);
    gc::collect();
    std::cout << "Read head after collection: " << head->value << '\n';
    gc::report_idle(1);

    head.reset();
    auto sweep = gc::collect();
    std::cout << "After dropping head: freed=" << sweep.freed << " live=" << sweep.live << '\n';
    return sweep.freed == 2 && sweep.live == 0 && !observer ? 0 : 1;
}
