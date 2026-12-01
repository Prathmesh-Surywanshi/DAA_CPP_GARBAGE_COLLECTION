/*
Graph: A <-> B <-> C. The cycles A-B-A and B-C-B share B. Drop every external root.
EXPECTED output:
ACTUAL garbage cycle: A#1, B#2, C#3 (strongly connected group)
ACTUAL cycle_groups=1 unreachable=3 freed=3
PASS
*/
#include <gclab/gclab.hpp>
#include <iostream>
#include <sstream>
#include <vector>

struct Node : gc::GCObject {
    gc::member_ptr<Node> left, right;
    void trace(gc::Visitor& v) const override { v.visit(left); v.visit(right); }
};

int main() {
    gc::set_log_level(gc::LogLevel::quiet);
    auto a = GC_NEW_NAMED("A", Node);
    auto b = GC_NEW_NAMED("B", Node);
    auto c = GC_NEW_NAMED("C", Node);
    a->right = b;
    b->left = a;
    b->right = c;
    c->left = b;
    const std::vector<gc::Size> expected_ids{a.get()->id(), b.get()->id(), c.get()->id()};
    a.reset(); b.reset(); c.reset();

    std::ostringstream report;
    const auto garbage = gc::analyze(report);
    std::istringstream lines(report.str());
    std::vector<std::string> groups;
    for (std::string line; std::getline(lines, line); )
        if (line.find("  garbage cycle: ") == 0) {
            groups.push_back(line.substr(2));
            std::cout << "ACTUAL " << groups.back() << '\n';
        }
    const auto sweep = gc::collect();
    std::cout << "ACTUAL cycle_groups=" << groups.size() << " unreachable=" << garbage.size()
              << " freed=" << sweep.freed << '\n';
    const bool pass = groups.size() == 1 && groups.front() == "garbage cycle: A#1, B#2, C#3 (strongly connected group)"
                      && garbage == expected_ids && sweep.freed == 3 && sweep.live == 0;
    std::cout << (pass ? "PASS\n" : "FAIL\n");
    return pass ? 0 : 1;
}
