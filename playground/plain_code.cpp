// Predicted graph at report: global -> Live(1) -> Live(2); lost A(3) <-> B(4).
// GCLAB_BASELINE removes the observer for an independent Valgrind run on the same allocations.
#ifndef GCLAB_BASELINE
#include "gclab/transparent.hpp"
#endif
#include <cstdio>

struct Node { int value; Node* next; };
Node* live_list;

void finish_edit() {
    Node* a = new Node{3, nullptr};
    Node* b = new Node{4, a};
    a->next = b;
    
    // Both local owners leave scope. No program root points into this cycle.
}

int main() {
    live_list = new Node{1, nullptr};
    live_list->next = new Node{2, nullptr};
    finish_edit();
    std::puts("Prediction: live list 2 reachable; detached cycle 2 unreachable.");
#ifndef GCLAB_BASELINE
    gclab::report();
    gclab::why_alive(live_list->next);
#endif
    delete live_list->next;
    delete live_list;
    live_list = nullptr;
    // The detached cycle intentionally remains outstanding for the exit/leak check.
}
