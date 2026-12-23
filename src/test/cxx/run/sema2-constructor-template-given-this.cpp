/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.expr]/2: this is type-dependent in a class template: a constructor template of another class takes the specialization's, in every form of initialization */
struct Block {
    int id;
};
struct Graph {
    Block block{7};
    Block *make() { return &block; }
    Graph &assembler() { return *this; }
};
struct Base {
    Block *b;
    explicit Base(Block *b, int) : b(b) {}
};
struct Label : Base {
    template <class R> explicit Label(R *r, int k = 1) : Base(r->assembler().make(), k) {}
};
struct Handle {
    Block *b;
    template <class R> Handle(R *r) : b(r->assembler().make()) {}
};
struct Pair {
    Handle h;
    int i;
};
int id(Handle h) { return h.b->id; }
template <class A> struct Reducer : A {
    Label member;
    Handle initialized = this;
    Label listed{this};
    Reducer() : member(this) {}
    Handle returned() { return this; }
    int sum()
    {
        Label direct(this), list{this, 2};
        Handle copied = this;
        const Handle &bound = this;
        auto *made = new Label(this);
        int total = made->b->id + Label(this).b->id + Label{this, 1}.b->id;
        delete made;
        Pair pair{this, 1}, pairs[] = {{this, 2}, {this, 3}};
        Reducer *r = this;
        total += static_cast<Handle>(r).b->id + ((Handle)this).b->id;
        return total + direct.b->id + list.b->id + copied.b->id + bound.b->id + pair.h.b->id + pairs[1].h.b->id +
               id(this) + returned().b->id + member.b->id + initialized.b->id + listed.b->id;
    }
};
int main()
{
    Reducer<Graph> r;
    return r.sum() != 16 * 7;
}
