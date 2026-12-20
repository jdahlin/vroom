/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.link] extern "C" (symbols = clang's), static_assert at
   namespace, class and block scope, member alias and empty declarations */
extern "C" int add(int a, int b) { return a + b; }
extern "C" {
int twice(int x) { return x * 2; }
int counter = 3;
static int hidden(int x) { return x; }
}
extern "C" int declared_only;
extern "C++" int cxx(int x) { return hidden(x); }
namespace n { extern "C" int in_namespace(int x) { return x + 1; } }
extern "C" int in_namespace(int);
struct S { ; static_assert(4 == 4); using T = int; T member; };
int use(S *) { return 1; }
static_assert(true, "fine");
int f() { static_assert(1 + 1 == 2); return add(1, 2); }
int main() { return add(2, 3) + twice(counter) - 11 + f() - 3 + cxx(0) + use(0) - 1 + in_namespace(-1); }
