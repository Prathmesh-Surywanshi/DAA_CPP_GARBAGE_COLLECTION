#include "gclab/transparent.hpp"
#include "oracle.hpp"

struct Node {
    Node *next;
};
std::size_t ids[3];
void make_chain() {
    auto *a = new Node{};
    a->next = new Node{};
    a->next->next = new Node{};
    ids[0] = gclab::allocation_id(a);
    ids[1] = gclab::allocation_id(a->next);
    ids[2] = gclab::allocation_id(a->next->next);
}
int main() {
    make_chain();
    gclab::report();
    const bool roots[]{false, false, false}, edges[][3]{{false, true, false}, {false, false, true}, {}};
    return compare_graph("lost chain", ids, roots, edges);
}
