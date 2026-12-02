// [except.spec]/5: a noexcept function whose callees are not declared
// noexcept keeps std::terminate where an exception reaches it.  The lowering
// drops the handler only when no callee can throw (inferred from their
// bodies, mutual recursion included), so that it can be inlined.
namespace std {
using terminate_handler = void (*)();
terminate_handler set_terminate(terminate_handler) noexcept;
}
extern "C" void _Exit(int);

static int depth;
struct leaf {
    int v;
    leaf(int x) : v(x) {}  // cannot throw, not declared so
};
struct pair {
    leaf a, b;
    pair(int x, int y) noexcept : a(x), b(y) {}  // handler dropped
};
int odd(int n);
int even(int n) { return n == 0 ? 1 : odd(n - 1); }
int odd(int n) { return n == 0 ? 0 : even(n - 1); }
int parity(int n) noexcept { return even(n); }  // handler dropped

int thrower(int n) {
    if (n > 2)
        throw n;
    return n;
}
int middle(int n) { return thrower(n) + 1; }  // throws through its callee
int guarded(int n) noexcept { return middle(n); }  // handler kept

static void on_terminate() { _Exit(depth == 7 ? 0 : 3); }

int main() {
    std::set_terminate(on_terminate);
    pair p(3, 4);
    if (p.a.v + p.b.v != 7 || parity(10) != 1 || parity(7) != 0)
        return 1;
    depth = guarded(1) + 5;  // 7
    try {
        guarded(5);  // terminates: never caught here
    } catch (int) {
        return 4;
    }
    return 2;
}
