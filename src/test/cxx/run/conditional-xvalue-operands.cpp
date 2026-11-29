// std: c++20
// [expr.cond]/4.2: E2 an xvalue: the target is rvalue reference to T2, bound
// directly (a derived xvalue to its base); where it cannot be, /4.3 (a class
// with only an explicit conversion function, optional : nullopt_t)
struct base {
	int a = 1;
};
struct derived : base {
	derived()
	{
		a = 2;
	}
};
struct nothing {
	int n = 0;
};
struct maybe {
	int v = 3;
	maybe() = default;
	maybe(nothing) : v(4) {}
	explicit operator bool() const
	{
		return v != 0;
	}
};

template <class T> T &&make() noexcept;
template <class A, class B> using common = decltype(true ? make<A>() : make<B>());
template <class A, class B> constexpr bool same = __is_same(A, B);

static_assert(same<common<base, derived>, base &&>);
static_assert(same<common<derived, base>, base &&>);
static_assert(same<common<maybe, nothing>, maybe>);

static int read(bool pick, base &b, derived &d)
{
	base &&r = pick ? static_cast<base &&>(b) : static_cast<derived &&>(d);
	return r.a;
}

int main()
{
	base b;
	derived d;
	if (read(true, b, d) != 1 || read(false, b, d) != 2)
		return 1;
	base &&r = false ? static_cast<base &&>(b) : static_cast<derived &&>(d);
	if (&r != &d)
		return 2;
	maybe m;
	nothing n;
	volatile bool pick = false;
	return (pick ? static_cast<maybe &&>(m) : static_cast<nothing &&>(n)).v != 4;
}
