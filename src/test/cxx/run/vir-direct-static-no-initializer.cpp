// [stmt.dcl]/3 a static local of a class without an initializer and without
// a destructor needs no guard: zero-initialized storage
/* cxx-run-vflags: -fvir-cxx=only */
struct Slot {
    long value;
    virtual long get() { return value; }
};

long count()
{
    static Slot slot;
    static long total;
    slot.value += 2;
    return slot.get() + ++total;
}

int main()
{
    count();
    return count() != 5;
}
