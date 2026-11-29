// std: c++20
// a deduction guide template with a requires-clause is a candidate
// ([over.match.class.deduct]/1.3), checked as any template's constraints
// ([temp.constr.decl]); a placeholder's functional cast in a signature is
// mangled cv <template-name> ([abi:expressions])
namespace N {
template <class T> constexpr bool integral = __is_integral(T);
template <class T> struct keep {
	using type = T;
};
template <class A, class B> struct view {
	int s;
	explicit view(A) : s(0) {}
	explicit view(typename keep<A>::type, typename keep<B>::type) : s(1) {}
};
template <class A, class B>
	requires integral<A>
view(A, B) -> view<A, B>;
template <class A> struct one {
	int s;
	one(A a) : s(a) {}
};
template <class A> using same = A;
}

template <class T> T &&forward(T &t) noexcept
{
	return static_cast<T &&>(t);
}

struct factory {
	template <class A, class B>
	auto operator()(A &&a, B &&b) const -> decltype(N::view(forward<A>(a), forward<B>(b)).s)
	{
		return 2;
	}
	template <class A> auto operator()(A &&a) const -> decltype(N::one(forward<A>(a)))
	{
		return N::one(forward<A>(a));
	}
	template <class A>
		requires requires(A a) { N::one<N::same<A>>(forward<A>(a)); }
	int f(A &&a) const
	{
		return N::one<N::same<A>>(forward<A>(a)).s;
	}
};

int main()
{
	factory make;
	int x = make(2, 3);
	if (x != 2)
		return 1;
	if (make(5).s != 5)
		return 2;
	return make.f(7) != 7;
}
