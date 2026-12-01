/* [except.spec]/8: an implicit copy or move constructor's specification
   does not involve default member initializers, so it is known while they
   are still pending ([class.mem]/6: the enclosing class is incomplete) */
/* a member that makes the implicit copy and move non-trivial */
struct Counted {
    Counted() noexcept = default;
    Counted(const Counted &) noexcept {}
};

struct Outer {
    struct Inner {
        Counted c;
        int n = 3;
    };
    static constexpr bool copy = __is_nothrow_constructible(Inner, const Inner &);
    static constexpr bool move = __is_nothrow_constructible(Inner, Inner &&);
};

static_assert(Outer::copy, "");
static_assert(Outer::move, "");

int main()
{
    return Outer::copy && Outer::move && Outer::Inner{}.n == 3 ? 0 : 1;
}
