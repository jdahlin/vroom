/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.attr.grammar]/5 standard attributes where they may not
   appertain, and their attribute-argument-clauses, on clang's lines:
   errors, or (nodiscard, maybe_unused elsewhere) ignored with a warning */
namespace [[nodiscard]] N1 {}
namespace [[noreturn]] N2 {}
namespace [[maybe_unused]] N3 {}
namespace [[carries_dependency]] N4 {}
[[nodiscard]] int v1;
[[noreturn]] int v2;
[[no_unique_address]] int v3;
[[likely]] int v4;
[[fallthrough]] int v5;
[[maybe_unused]] void f([[nodiscard]] int a, [[noreturn]] int b);
[[nodiscard]];
int d2 [[noreturn]];
typedef int n [[fallthrough]];
enum E { e1 [[noreturn]], e2 };
struct S {
    [[noreturn]] int m;
    int b [[noreturn]] : 3;
};
