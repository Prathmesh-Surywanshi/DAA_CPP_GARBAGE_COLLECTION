/*
Graph: Root -> Left -> Leaf and Root -> Right -> the same Leaf. Cut Root's two edges in turn.
EXPECTED output:
ACTUAL initial_live=4 after_left_cut=3 leaf_present=1 after_right_cut=1 leaf_present=0
PASS
*/
#include <gclab/gclab.hpp>
#include <iostream>

struct Node : gc::GCObject {
    gc::member_ptr<Node> left, right;
    void trace(gc::Visitor& v) const override { v.visit(left); v.visit(right); }
};

int main() {
    gc::set_log_level(gc::LogLevel::quiet);
    auto root = GC_NEW(Node);
    auto left = GC_NEW(Node);
    auto right = GC_NEW(Node);
    auto leaf = GC_NEW(Node);
    root->left = left; root->right = right;
    left->left = leaf; right->left = leaf;
    gc::weak_gc_ptr<Node> observer(leaf);
    left.reset(); right.reset(); leaf.reset();

    const auto initial = gc::collect();
    root->left.reset();
    const auto first_cut = gc::collect();
    const bool leaf_with_one_path = bool(observer);
    root->right.reset();
    const auto second_cut = gc::collect();
    const bool leaf_with_no_path = bool(observer);
    std::cout << "ACTUAL initial_live=" << initial.live << " after_left_cut=" << first_cut.live
              << " leaf_present=" << leaf_with_one_path << " after_right_cut=" << second_cut.live
              << " leaf_present=" << leaf_with_no_path << '\n';
    root.reset();
    gc::collect();
    const bool pass = initial.live == 4 && first_cut.live == 3 && first_cut.freed == 1
                      && leaf_with_one_path && second_cut.live == 1 && second_cut.freed == 2 && !leaf_with_no_path;
    std::cout << (pass ? "PASS\n" : "FAIL\n");
    return pass ? 0 : 1;
}
