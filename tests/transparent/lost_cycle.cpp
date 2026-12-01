#include "gclab/transparent.hpp"
#include "oracle.hpp"

struct Node {
    Node *next;
};
std::size_t ids[2];
void make_cycle() {
    auto *a = new Node{};
    auto *b = new Node{a};
    a->next = b;
    ids[0] = gclab::allocation_id(a);
    ids[1] = gclab::allocation_id(b);
}
int main() {
    make_cycle();
    auto result = gclab::report();
    const bool roots[]{false, false}, edges[][2]{{false, true}, {true, false}};
    int mismatch = compare_graph("lost cycle", ids, roots, edges);
    return mismatch || result.cycles != 1;
}
