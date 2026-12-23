/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.prim.req]/6, [meta.unary.prop]: a requirement not met while a type
   trait tries a constructor is no error of the trait's */
struct Span {
    template <class R>
        requires requires(R r) { r.begin(); }
    Span(R &&)
    {
    }
};

struct Kept {
    int value = 3;
    Kept() = default;
    Kept(const Kept &) = default;
    explicit Kept(Span)
    {
        value = 0;
    }
};

static_assert(__is_constructible(Kept, const Kept &));

int main()
{
    Kept a;
    Kept b(a);
    return b.value - 3;
}
