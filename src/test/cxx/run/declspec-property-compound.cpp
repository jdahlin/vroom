// [ext:microsoft_declspec] a compound assignment to a property and its
// increment and decrement are put=(get= op value): get= once, then put=;
// C::p in a member function of a derived class is this->C::p.
/* cxx-run-flags: -fms-extensions */
#include <stdio.h>
struct Box {
    __declspec(property(get = get_value, put = set_value)) int value;
    int stored;
    int reads, writes;
    int get_value() { reads++; return stored; }
    void set_value(int v) { writes++; stored = v; }
    void step() { value += 5; value *= 3; ++value; value--; }
};
struct Num {
    int n;
    Num operator*(int k) const { Num r = {n * k}; return r; }
    Num operator+(int k) const { Num r = {n + k}; return r; }
};
template <class T> struct Wrapped {
    __declspec(property(get = get_value, put = set_value)) T value;
    T stored;
    T get_value() { return stored; }
    void set_value(T v) { stored = v; }
    void g() { value++; }
    void h() { value *= 2; }
};
struct Derived : Box {
    int qualified() { Box::value = 2; Box::value += 1; return Box::value; }
};
int main() {
    Box b = {1, 0, 0};
    b.step();
    Box *p = &b;
    p->value -= 4;
    b.value++;
    --b.value;
    Wrapped<int> w;
    w.stored = 10;
    w.g();
    w.h();
    Wrapped<Num> x;
    x.stored.n = 3;
    x.g();
    x.h();
    Derived d;
    d.stored = d.reads = d.writes = 0;
    int q = d.qualified();
    printf("%d %d %d %d %d %d %d\n", b.stored, b.reads, b.writes, w.stored,
           x.stored.n, q, d.writes);
    return 0;
}
