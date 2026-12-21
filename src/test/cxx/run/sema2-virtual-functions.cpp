/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [class.virtual] virtual functions: calls dispatched through the
   virtual table to the final overrider ([class.virtual]/2), override and
   final, a virtual destructor (its deleting destructor in the table), the
   table and type_info emitted with the key function or in each unit that
   uses them ([abi:vague-vtable]), a virtual call in a constructor calling
   its own class's ([class.cdtor]/4) */
int log_ = 0;
struct Base {
    int tag = 1;
    virtual int value() const { return tag; }
    virtual int twice() const { return 2 * value(); }
    virtual ~Base() { log_ = log_ * 10 + 1; }
};
struct Mid : Base {
    int extra = 5;
    Mid() { seen = value(); }
    int seen = 0;
    int value() const override { return tag + extra; }
};
struct Leaf final : Mid {
    int value() const final { return 100; }
    ~Leaf() { log_ = log_ * 10 + 3; }
};
struct Key {
    virtual int k();
    int x = 4;
};
int Key::k() { return x; }
static int through(const Base &b) { return b.twice(); }
int main()
{
    Leaf leaf;
    Mid mid;
    Base base;
    Key key;
    int r = (through(leaf) != 200) + 2 * (through(mid) != 12) +
            4 * (through(base) != 2) + 8 * (leaf.seen != 6) +
            16 * (key.k() != 4);
    return r;
}
