# Convert my own class to GCLab

Start with [template_blank.cpp](template_blank.cpp). Its two-node list gives you one root, one heap edge, and a tail you can observe during collection. Run it from the project folder with `.\run.bat playground\template_blank.cpp`.

### Before — a manually owned list

```cpp
struct Node {
    int value;
    Node* next;
};

int main() {
    Node* head = new Node{10, nullptr};
    head->next = new Node{20, nullptr};

    while (head) {
        Node* next = head->next;
        delete head;
        head = next;
    }
}
```

### After — a traced list

```cpp
#include <gclab/gclab.hpp>

struct Node : public gc::GCObject {
    int value;
    gc::member_ptr<Node> next;
    explicit Node(int initial) : value(initial) {}
    void trace(gc::Visitor& visitor) const override { visitor.visit(next); }
};

int main() {
    gc::gc_ptr<Node> head = GC_NEW_NAMED("Head", Node, 10);
    gc::gc_ptr<Node> tail = GC_NEW_NAMED("Tail", Node, 20);
    head->next = tail;                   // Assign a gc_ptr directly to a member_ptr.
    gc::weak_gc_ptr<Node> observer(tail);
    tail.reset();                        // The list now has one external root.

    gc::analyze();                       // Predict what a collection would reclaim.
    gc::why_alive(observer);             // Shows Head -> Tail without adding a root.
    gc::collect();                       // Both nodes survive.
    gc::report_idle(1);                  // Reachable nodes with no recent wrapper -> access.
    head.reset();
    gc::collect();                       // Both nodes are reclaimed.
}
```

**When adapting your class**, keep ordinary data fields such as `int value`. Change each strong reference to another managed object into a `gc::member_ptr<T>` and visit it in `void trace(gc::Visitor& visitor) const override`. For a container, loop over its elements and call `visitor.visit(element)` on each one. Keep an external `gc::gc_ptr<T>` for as long as the application owns the graph. GCLab takes over destruction of the managed nodes.

**When demonstrating idle tracking**, one unit is one completed collection. The runnable template reads `head->value` after the first sweep. That refreshes Head's access epoch, so only Tail appears in `gc::report_idle(1)`. A raw pointer obtained with `get()` neither registers an owner nor records an access. If its target is collected, that pointer dangles.
