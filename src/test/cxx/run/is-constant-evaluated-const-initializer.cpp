// [expr.const]/2, /14: a const integral variable's initializer is
// manifestly constant-evaluated when constant initialization is tried:
// std::is_constant_evaluated() is true there; an initializer that is no
// constant expression even so is evaluated at run time, where it is false.
int dummy = 7;
const int n = __builtin_is_constant_evaluated() ? 4 : dummy;
static_assert(n == 4);
const int n2 = __builtin_is_constant_evaluated() ? dummy : 42;
static_assert(noexcept(__builtin_is_constant_evaluated()));

struct S {
    static const int x = __builtin_is_constant_evaluated();
};
static_assert(S::x == 1);

int local(int x) {
    const int k = __builtin_is_constant_evaluated() ? 3 : x;
    static_assert(k == 3);
    const int r = __builtin_is_constant_evaluated() ? x : 5;
    return k + r;
}

int main() {
    if (n != 4 || n2 != 42 || S::x != 1)
        return 1;
    return local(1) != 8;
}
