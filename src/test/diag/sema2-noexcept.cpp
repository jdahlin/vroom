/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [except.spec] and [expr.unary.noexcept] as clang diagnoses them:
   the noexcept-specifier's argument, redeclarations that differ in it, a
   conversion that would drop it the wrong way, an operand with side
   effects, and failed static_asserts of noexcept */
void f() noexcept;
void g();
int u(int);
int q;
void narrowed() noexcept(2);
void not_constant() noexcept(q);
void f();
void g() noexcept;
void (*pn)() noexcept = g;
static_assert(!noexcept(q = u(2)));
static_assert(noexcept(g()));
static_assert(noexcept((u(1))));
static_assert(!noexcept(f()), "f is noexcept");
