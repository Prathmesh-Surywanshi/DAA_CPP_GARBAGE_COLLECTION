#pragma once
#include <gclab/gclab.hpp>

struct Item : gc::GCObject {
    gc::member_ptr<Item> next;
    void trace(gc::Visitor &visitor) const override { visitor.visit(next); }
};
