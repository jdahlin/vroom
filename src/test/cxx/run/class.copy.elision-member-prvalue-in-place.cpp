// [class.copy.elision]/1, [dcl.init]/17.6.1, [class.base.init]/7: a member
// whose mem-initializer is a prvalue of its own class (V8's regexp
// Builder: text_builder_(TextBuilder<mode>{zone, &terms_, flags})) is
// that object: its constructor runs on the member, no copy or move.  A
// temporary copied in as bytes left the member's small vector pointing
// at the temporary's inline storage (d8 crashed on /a[b]c/)
static int copies, moves;
struct small_vector {
    small_vector() : begin(storage) {}
    small_vector(const small_vector &o) : begin(storage) {
        storage[0] = o.storage[0];
        copies++;
    }
    small_vector(small_vector &&o) : begin(storage) {
        storage[0] = o.storage[0];
        moves++;
    }
    int *begin;
    int storage[4] = {};
};
template <int M> struct text_builder {
    text_builder(int z, int *t) : zone(z), terms(t) { text.storage[0] = z; }
    int zone;
    int *terms;
    small_vector text;
};
template <int M> struct builder {
    builder(int z) : terms(0), text(text_builder<M>{z, &terms}) {}
    int terms;
    text_builder<M> text;
};
struct parenthesized {
    parenthesized(int z) : text(text_builder<0>(z, nullptr)) {}
    text_builder<0> text;
};
int main() {
    builder<1> b(3);
    parenthesized p(4);
    if (b.text.text.begin != b.text.text.storage || b.text.terms != &b.terms ||
        b.text.text.storage[0] != 3)
        return 1;
    if (p.text.text.begin != p.text.text.storage || p.text.text.storage[0] != 4)
        return 2;
    return copies + moves;
}
