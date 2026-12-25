/* cxx-run-flags: -std=c++20 */
// [ext:clang_diagnose_if], [impl.clang]: __builtin_constant_p of a parameter
// in a condition asks of the call's argument (simde's
// SIMDE_REQUIRE_CONSTANT_RANGE).
#define REQUIRE(e, m) __attribute__((diagnose_if(!(e), m, "error")))
static inline int lane(int, const int n)
    REQUIRE(__builtin_constant_p(n), "`n' must be constant")
        REQUIRE(n >= 0 && n <= 3, "out of range")
{
    return n;
}
static int chosen(int n) __attribute__((enable_if(__builtin_constant_p(n), "")))
{
    return n;
}
static int chosen(...) { return 100; }
enum { two = 2 };
int main(int argc, char **)
{
    const int one = 1;
    if (chosen(5) != 5 || chosen(argc) != 100)
        return 1;
    return lane(argc, 0) + lane(argc, one) + lane(argc, two) - 3;
}
