#include "gclab/transparent.hpp"
#include <memory>
#include <string>
#include <cstdio>

int *before_main = new int(7);
struct Throws {
    Throws() { throw 1; }
};
int main() {
    std::puts("Static int and explicitly scoped runtime int belong to startup/runtime.");
    int *runtime_cache;
    {
        gclab::RuntimeScope library_activity;
        runtime_cache = new int(11);
    }
    auto *array = new (std::nothrow) int[5]{};
    auto shared = std::make_shared<int>(3);
    std::string text(150, 'x');
    bool valid = array && gclab::allocation_id(array) == gclab::allocation_id(array + 3) &&
                 gclab::allocation_id(array) && gclab::allocation_id(shared.get()) &&
                 gclab::allocation_id(text.data());
    auto before = gclab::report();
    try {
        (void)(GCLAB_NEW Throws);
    } catch (int) {
    }
    valid = valid && gclab::report().blocks == before.blocks;
#if defined(__cpp_aligned_new)
    struct alignas(128) Wide {
        char bytes[128];
    };
    auto *wide = GCLAB_NEW Wide[2]{};
    valid = valid && reinterpret_cast<std::uintptr_t>(wide) % 128 == 0 && gclab::allocation_id(wide) &&
            gclab::allocation_id(wide + 1) == gclab::allocation_id(wide);
    delete[] wide;
#endif
    delete[] array;
    delete runtime_cache;
    // Keep before_main allocated to exercise exit grouping.
    std::puts(valid ? "Allocation forms: PASS" : "Allocation forms: FAIL");
    return valid ? 0 : 1;
}
