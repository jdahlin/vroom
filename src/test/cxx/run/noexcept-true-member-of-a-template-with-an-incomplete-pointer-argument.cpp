// [temp.inst]/15, [except.spec]: a member's noexcept(true) names nothing, so
// it is known when the class argument (a pointer to an incomplete class) has
// no definition (CodeRabbit on protobuf's deferred noexcept-specifiers).
struct Incomplete;
template <class T> struct H {
    static void f() noexcept(true);
};
H<Incomplete *> h;
static_assert(noexcept(H<Incomplete *>::f()));
int main() { return 0; }
