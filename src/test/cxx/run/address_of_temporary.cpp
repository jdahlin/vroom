/* cxx-run-flags: -Wno-error=address-of-temporary */
// [impl.clang] the address of a class temporary is a warning in clang: the
// pointer is to the temporary, alive to the end of the full-expression
struct X {
    int v;
    X(int a) : v(a) {}
    ~X() { ++destroyed; }
    static int destroyed;
};
int X::destroyed = 0;
static int read(const X *p) { return p->v; }
int main() {
    int r = read(&X(7)) + read(&X(5));
    return r == 12 && X::destroyed == 2 ? 0 : 1;
}
