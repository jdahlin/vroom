// [class.temporary]/4: member function call, static member access, and base
// data member access on an aggregate prvalue at namespace scope.
struct Base {
    int x;
};
struct Derived : Base {
    static constexpr int k = 5;
    int get() const { return x; }
    constexpr int cget() const { return x; }
};
int f();
int a = Derived{3}.get();
int b = Derived{f()}.k;
int c = Derived{f()}.x;
constexpr int d = Derived{3}.cget();
static_assert(d == 3);
