import parts;
int &other();
int other_closed();
static_assert(cube(3) == 27);
static_assert(sizeof(only_named(1)) == sizeof(long));
int array[cube(2)];
struct Mine : Derived { int kind() override { return Derived::kind() + 1; } };
int main() {
    Base *p = make();
    if (p->kind() != 2 || trace[0] != 2) return 1;
    delete p;
    if (traced != 3 || trace[1] != 20 || trace[2] != 10) return 2;
    { Mine m; Base &b = m; if (b.kind() != 3) return 3; }
    if (traced != 6) return 4;
    if (sizeof array != 8 * sizeof(int)) return 5;
    if (defaulted() != 7 || defaulted(1) != 1 || Counted{}.n != 8) return 6;
    if (applied([](int x) { return x; }) != 10 || chosen()(4) != 8) return 7;
    if (counter() != 7 || other() != 8 || &other() != &counter() || counter() != 9) return 8;
    if (closed(5) != 28 || other_closed() != 28) return 9;
    Pair a{1, 2}, b{1, 2};
    if (sum(a) != 3 || product(a) != 2 || !(a == b) || !a) return 10;
    if (bound() != 1 || bound_later() != 2) return 11;
    if (uses_early(4) != 5) return 12;
    return 0;
}
