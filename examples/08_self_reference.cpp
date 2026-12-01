/*
Graph: root -> Loop, Loop -> Loop. Drop the root and leave the self-edge intact.
EXPECTED output:
ACTUAL rooted_live=1 self_cycles=1 unreachable=1 freed=1
PASS
*/
#include <gclab/gclab.hpp>
#include <iostream>
#include <sstream>

struct Loop : gc::GCObject {
    gc::member_ptr<Loop> self;
    void trace(gc::Visitor& v) const override { v.visit(self); }
};

int main() {
    gc::set_log_level(gc::LogLevel::quiet);
    auto root = GC_NEW_NAMED("Loop", Loop);
    root->self = root;
    const auto id = root.get()->id();
    const auto rooted = gc::collect();
    root.reset();

    std::ostringstream report;
    const auto garbage = gc::analyze(report);
    std::istringstream lines(report.str());
    std::size_t self_cycles = 0;
    for (std::string line; std::getline(lines, line); )
        if (line == "  garbage cycle: Loop#" + std::to_string(id) + " (self-loop)")
            ++self_cycles;
    const auto sweep = gc::collect();
    std::cout << "ACTUAL rooted_live=" << rooted.live << " self_cycles=" << self_cycles
              << " unreachable=" << garbage.size() << " freed=" << sweep.freed << '\n';
    const bool pass = rooted.live == 1 && self_cycles == 1 && garbage == std::vector<gc::Size>{id}
                      && sweep.freed == 1 && sweep.live == 0;
    std::cout << (pass ? "PASS\n" : "FAIL\n");
    return pass ? 0 : 1;
}
