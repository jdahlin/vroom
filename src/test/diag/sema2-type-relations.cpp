/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:clang_type_traits]: clang's errors, and what sema2 refuses of the
   traits rather than answering */
struct B {};
struct I;
static_assert(__is_base_of(B, I));
static_assert(__is_constructible(I));
static_assert(__is_assignable(int));
struct X { X(int); };
static_assert(__is_convertible(int, X));
static_assert(__is_constructible(const int &, int));
