// the same with a destructor: the temporary is destroyed at the end of its
// full-expression, at namespace scope too
static int destroyed;
struct A {
    int v;
    ~A() { destroyed++; }
    template <class T> int get(T x) { return v + x; }
};
int r = A{3}.get(4);
int f() { return A{1}.get(1); }
int main() {
    int q = f();
    return (r == 7 ? 0 : 1) + (q == 2 ? 0 : 2) + (destroyed == 2 ? 0 : 4);
}
