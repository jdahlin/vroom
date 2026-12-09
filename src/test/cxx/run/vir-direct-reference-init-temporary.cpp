// [class.temporary]/4 a temporary made in the initializer of a reference that
// binds to something else is destroyed at the end of the declaration
/* cxx-run-vflags: -fvir-cxx=only */
static int live, destroyed;

struct Pair {
    int key;
    long value;
    Pair(int k, long v) : key(k), value(v) { live++; }
    Pair(const Pair &o) : key(o.key), value(o.value) { live++; }
    ~Pair() { live--; destroyed++; }
};
struct Table {
    long slots[2] = {0, 0};
    long &insert(const Pair &p) { return slots[p.key]; }
};

int main()
{
    Table t;
    long &slot = t.insert({1, 40});
    if (live != 0 || destroyed != 1)
        return 1;
    slot = 2;
    return t.slots[1] != 2;
}
