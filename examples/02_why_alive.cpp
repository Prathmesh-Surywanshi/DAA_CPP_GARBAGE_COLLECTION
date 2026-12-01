#include "item.hpp"

// Expected: root Editor#1 -> Document#2 -> Texture#3.
int main() {
    auto editor = GC_NEW_NAMED("Editor", Item), doc = GC_NEW_NAMED("Document", Item);
    auto texture = GC_NEW_NAMED("Texture", Item);
    editor->next = doc;
    doc->next = texture;
    gc::weak_gc_ptr<Item> observer(texture);
    doc.reset();
    texture.reset();
    gc::why_alive(observer);
    editor.reset();
    gc::collect();
}
