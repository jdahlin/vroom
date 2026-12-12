// [ext:microsoft_declspec] a __declspec(property) read calls its get=
// function, an assignment to it its put= function with the right operand.
/* cxx-run-flags: -fms-extensions */
#include <stdio.h>
struct Counter {
    __declspec(property(get = get_value, put = set_value)) int value;
    int stored;
    int reads, writes;
    int get_value() { reads++; return stored * 10; }
    void set_value(int v) { writes++; stored = v; }
};
struct Callable {
    int operator()() { return 42; }
};
struct Holder {
    __declspec(property(get = make)) Callable call;
    Callable make() { return Callable(); }
};
int main() {
    Counter c = {0, 0, 0};
    c.value = 4;
    int a = c.value + 1;
    Counter *p = &c;
    p->value = a;
    Holder h;
    printf("%d %d %d %d %d\n", a, p->value, c.reads, c.writes, h.call());
    return 0;
}
