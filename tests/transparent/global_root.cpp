#include "gclab/transparent.hpp"
#include "oracle.hpp"

int *interior;
std::size_t ids[1];
void install() {
    auto *owner = GCLAB_NEW int[4]{};
    ids[0] = gclab::allocation_id(owner);
    interior = owner + 2;
}
int main() {
    install();
    gclab::report();
    gclab::why_alive(interior);
    const bool roots[]{true}, edges[][1]{{false}};
    int result = compare_graph("global interior pointer", ids, roots, edges);
    delete[] (interior - 2);
    interior = nullptr;
    return result;
}
