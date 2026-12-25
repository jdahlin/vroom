/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [ext:clang_type_traits]: reference temporaries of a base that is
   private or ambiguous; implicit-lifetime classes by their eligible
   constructors and destructor; a reference member makes no standard-layout
   class ([class.prop]/3) */
struct B {};
struct D : private B {};
struct L : B {};
struct R : B {};
struct Both : L, R {};
struct Public : B {};
static_assert(!__reference_constructs_from_temporary(const B &, D));
static_assert(!__reference_converts_from_temporary(const B &, Both));
static_assert(__reference_constructs_from_temporary(const B &, Public));

struct Private {
    Private(int);

  private:
    ~Private() = default;
};
struct None {
    None() = delete;
    None(const None &) = delete;
    None(None &&) = delete;
};
struct Copies {
    Copies() {}
    Copies(const Copies &) = default;
};
struct Dies {
    Dies() = default;
    ~Dies() = delete;
};
struct Moves {
    Moves(int);
    Moves(const Moves &) = delete;
    Moves(Moves &&) = default;
};
struct NoDefault {
    NoDefault() = delete;
    int x;
};
static_assert(__builtin_is_implicit_lifetime(Private));
static_assert(!__builtin_is_implicit_lifetime(None));
static_assert(__builtin_is_implicit_lifetime(Copies));
static_assert(!__builtin_is_implicit_lifetime(Dies));
static_assert(__builtin_is_implicit_lifetime(Moves));
static_assert(__builtin_is_implicit_lifetime(NoDefault));

struct Derived : B {
    int &r;
};
struct Pointing : B {
    int *r;
};
struct RefX {
    int &r;
};
struct RefY {
    int &r;
};
struct PtrX {
    int *r;
};
struct PtrY {
    int *r;
};
static_assert(!__is_pointer_interconvertible_base_of(B, Derived));
static_assert(!__is_layout_compatible(RefX, RefY));
static_assert(!__is_standard_layout(RefX));
static_assert(!__is_pod(RefX));
static_assert(__is_pointer_interconvertible_base_of(B, Pointing));
static_assert(__is_layout_compatible(PtrX, PtrY));
static_assert(__is_standard_layout(PtrX));
static_assert(__is_pod(PtrX));
int main()
{
    return 0;
}
