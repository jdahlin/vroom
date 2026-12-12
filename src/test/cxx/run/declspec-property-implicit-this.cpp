// [ext:microsoft_declspec] a property named alone in a member function is
// this->property: a read calls get= on *this, an assignment put=.
/* cxx-run-flags: -fms-extensions */
#include <stdio.h>
struct Box {
    __declspec(property(get = get_value, put = set_value)) int value;
    int stored;
    int reads, writes;
    int get_value() { reads++; return stored + 100; }
    void set_value(int v) { writes++; stored = v; }
    int twice() { value = 7; int a = value; return a + value; }
};
template <class T> struct Wrapped {
    __declspec(property(get = get_value, put = set_value)) T value;
    T stored;
    T get_value() { return stored * 2; }
    void set_value(T v) { stored = v; }
    T bump() { value = value + 1; return value; }
};
int main() {
    Box b = {0, 0, 0};
    int r = b.twice();
    Wrapped<long> w;
    w.stored = 3;
    long s = w.bump();
    printf("%d %d %d %d %ld\n", r, b.stored, b.reads, b.writes, s);
    return 0;
}
