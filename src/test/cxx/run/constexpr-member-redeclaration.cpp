// std: c++17
// [depr.static.constexpr]/1: a constexpr static data member redeclared outside
// its class without an initializer keeps the in-class initializer: it is not
// default-initialized again, for a class with constructors, in a class, a
// class template and a partial specialization
struct type {
	int r;
	constexpr type() : r(0) {}
	constexpr type(int r) : r(r) {}
};
struct plain {
	static constexpr type value = type(5);
};
constexpr type plain::value;

template <class T, class E = void> struct of {
	static constexpr type value = type(1);
};
template <class T, class E> constexpr type of<T, E>::value;
template <class T> struct of<T *> {
	static constexpr type value = type(7);
};
template <class T> constexpr type of<T *>::value;

static_assert(plain::value.r == 5);
static_assert(of<int>::value.r == 1);
static_assert(of<int *>::value.r == 7);

static int read(const type &t)
{
	return t.r;
}

int main()
{
	return read(plain::value) + read(of<int>::value) + read(of<char *>::value) != 13;
}
