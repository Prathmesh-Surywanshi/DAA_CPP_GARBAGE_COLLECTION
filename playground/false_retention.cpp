#include "gclab/transparent.hpp"
#include <cstdint>
#include <cstdio>


std::uintptr_t old_values[4];
std::size_t id;

void leave_address_as_data() {
    int *p = new int(17);
    id = gclab::allocation_id(p);
    old_values[2] = reinterpret_cast<std::uintptr_t>(p);
    p = nullptr;
}
const char *observed() {
    return gclab::last_status(id) == gclab::Status::reachable ? "reachable" : "UNREACHABLE";
}

int main() {
    leave_address_as_data();
    gclab::report();
    std::printf("Stale integer in global buffer: %s\n", observed());
    for (auto &word : old_values)
        word = 0;
    gclab::report();
    std::printf("After clearing the buffer: %s\n", observed());
}
