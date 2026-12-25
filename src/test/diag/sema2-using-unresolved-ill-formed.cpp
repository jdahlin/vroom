/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [ext:clang_using_declarator_attributes]: a using_if_exists
   declarator that names nothing declares its name all the same */
int x = 42;
namespace N {}
namespace M {
using N::x __attribute__((using_if_exists));
int f() { return x; }
}
int qualified() { return M::x; }
namespace Before {
int x;
using N::x __attribute__((using_if_exists));
}
namespace After {
using N::x __attribute__((using_if_exists));
int x;
}
