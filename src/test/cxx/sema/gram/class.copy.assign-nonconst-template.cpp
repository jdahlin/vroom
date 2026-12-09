// [over.match.viable]/4: X& operator=(X&) = default does not bind a const
// source; an operator= template's const X& specialization does.
struct X {
    int n;
    X &operator=(X &) = default;
    template <class U> X &operator=(const U &)
    {
        return *this;
    }
};

static_assert(__is_assignable(X &, X &));
static_assert(__is_assignable(X &, const X &));

void f(X &a, X &b, const X &c) {
    a = b;
    a = c;
}
