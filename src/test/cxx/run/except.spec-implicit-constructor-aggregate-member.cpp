/* cxx-run-flags: -std=c++20 -fsema2 */
// [except.spec]/7, /8: an implicit constructor's exception specification
// with default member initializers that build an aggregate in place (one with
// a member that has a destructor) or call a function
struct Vector {
    int n = 0;
    ~Vector() {}
};
struct Throwing {
    int n;
    Throwing() : n(1) {}
    ~Throwing() {}
};
struct Curve {
    int x = 0;
    Vector points;
};
struct Image {
    float headroom = 0;
    Curve curve = {};
};
struct Other {
    Throwing t;
};
struct Holder {
    Other o = {};
};
Vector quiet() noexcept { return {}; }
Vector loud() { return {}; }
struct Quiet {
    Vector v = quiet();
};
struct Loud {
    Vector v = loud();
};
static_assert(noexcept(Image()) && noexcept(Quiet()));
static_assert(!noexcept(Holder()) && !noexcept(Loud()));
int main()
{
    Image i;
    Holder h;
    return i.curve.points.n + h.o.t.n - 1;
}
