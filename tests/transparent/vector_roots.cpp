#include "gclab/transparent.hpp"
#include "oracle.hpp"

#include <vector>
struct Node {
    int value;
};
std::size_t ids[3];
void populate(std::vector<Node *> &values) {
    values.reserve(2);
    values.push_back(new Node{10});
    values.push_back(new Node{20});
    ids[0] = gclab::allocation_id(values.data());
    ids[1] = gclab::allocation_id(values[0]);
    ids[2] = gclab::allocation_id(values[1]);
}
int main() {
    std::vector<Node *> values;
    populate(values);
    gclab::report();
    const bool roots[]{true, false, false}, edges[][3]{{false, true, true}, {}, {}};
    int result = compare_graph("stack vector -> buffer -> two nodes", ids, roots, edges);
    for (auto *node : values)
        delete node;
    return result;
}
