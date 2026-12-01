/*
Graph: Parent.child -> Child. First omit child from trace(), keeping Child independently rooted.
Then visit child, remove its external root, and repeat the collection with verify mode enabled.
EXPECTED output:
ACTUAL missing_field_warnings=1 repaired_warnings=0 reachable_after_repair=2
PASS
*/
#include <gclab/gclab.hpp>
#include <iostream>
#include <sstream>
#include <string>

struct Child : gc::GCObject {
    void trace(gc::Visitor&) const override {}
};

struct Parent : gc::GCObject {
    gc::member_ptr<Child> child;
    bool visit_child = false;
    void trace(gc::Visitor& v) const override {
        if (visit_child)
            v.visit(child);
    }
};

// Verify mode writes its diagnostics to cout before collect() starts marking.
gc::Collection collect_into(std::ostringstream& diagnostics) {
    auto* original = std::cout.rdbuf(diagnostics.rdbuf());
    try {
        auto result = gc::collect();
        std::cout.rdbuf(original);
        return result;
    } catch (...) {
        std::cout.rdbuf(original);
        throw;
    }
}

int main() {
    gc::set_log_level(gc::LogLevel::quiet);
    gc::set_verify(true);
    auto parent = GC_NEW_NAMED("Parent", Parent);
    auto child = GC_NEW_NAMED("Child", Child);
    parent->child = child;
    std::ostringstream before, after;
    const auto protected_sweep = collect_into(before);

    parent->visit_child = true;
    child.reset();
    const auto repaired = collect_into(after);

    const std::string warning = "[GC] possible missing member_ptr in trace():";
    auto count_warnings = [&](const std::string& text) {
        std::istringstream lines(text);
        std::size_t count = 0;
        for (std::string line; std::getline(lines, line); )
            if (line.find(warning) == 0)
                ++count;
        return count;
    };
    const auto missing = count_warnings(before.str());
    const auto fixed = count_warnings(after.str());
    const bool correct_field = before.str().find("Parent#1 offset ") != std::string::npos
                               && before.str().find(" resembles Child#2") != std::string::npos;
    std::cout << "ACTUAL missing_field_warnings=" << missing << " repaired_warnings=" << fixed
              << " reachable_after_repair=" << repaired.live << '\n';
    parent.reset();
    const auto cleanup = gc::collect();
    const bool pass = missing == 1 && correct_field && protected_sweep.live == 2
                      && fixed == 0 && repaired.live == 2 && cleanup.freed == 2;
    std::cout << (pass ? "PASS\n" : "FAIL\n");
    return pass ? 0 : 1;
}
