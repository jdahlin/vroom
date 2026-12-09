// [basic.link]/4, [impl.clang]: the linkage of specializations whose
// arguments nest the same specialization many times over (V8's turboshaft
// reducer stacks).  A local class of an inline function at the bottom has
// no linkage, but every translation unit names it, so no level is unit
// local and each query walks all of the arguments: each level names the
// one below twice, 2^depth classes for a query that does not remember its
// answers per class.
// -g spells each class's template arguments for the debugger, 2^28 times
// the innermost name unless bounded.
/* cxx-run-vflags: -g */
extern "C" int printf(const char *, ...);

template <class A, class B> struct P {
    static int depth() { return A::depth() + 1; }
};

inline auto make()
{
    struct Local {
        int zero = 0;
    };
    return Local{};
}
struct L0 {
    static int depth() { return make().zero; }
};
using B0 = decltype(make());
template <class T> struct Wrap {
    static int depth() { return 0; }
};

using L1 = P<L0, Wrap<B0>>;
using L2 = P<L1, L1>;
using L3 = P<L2, L2>;
using L4 = P<L3, L3>;
using L5 = P<L4, L4>;
using L6 = P<L5, L5>;
using L7 = P<L6, L6>;
using L8 = P<L7, L7>;
using L9 = P<L8, L8>;
using L10 = P<L9, L9>;
using L11 = P<L10, L10>;
using L12 = P<L11, L11>;
using L13 = P<L12, L12>;
using L14 = P<L13, L13>;
using L15 = P<L14, L14>;
using L16 = P<L15, L15>;
using L17 = P<L16, L16>;
using L18 = P<L17, L17>;
using L19 = P<L18, L18>;
using L20 = P<L19, L19>;
using L21 = P<L20, L20>;
using L22 = P<L21, L21>;
using L23 = P<L22, L22>;
using L24 = P<L23, L23>;
using L25 = P<L24, L24>;
using L26 = P<L25, L25>;
using L27 = P<L26, L26>;
using L28 = P<L27, L27>;

int main() { printf("%d\n", L28::depth()); }
