// std: c++20
// [over.built], [class.conv.fct]/2: explicit conversion functions and templates
// take no part in an operator's implicit conversions: a class with only those
// has no built-in candidate, so a requires-expression is false
struct view {
	template <class D = view> explicit operator bool() const
	{
		return true;
	}
};
struct flag {
	explicit operator int *() const
	{
		return nullptr;
	}
};
struct star {
	int operator*() const
	{
		return 3;
	}
	explicit operator bool() const
	{
		return true;
	}
};

template <class T> constexpr bool dereferences = requires(T t) { *t; };
template <class T> constexpr bool adds = requires(T t) { t + 1; };

static_assert(!dereferences<view>);
static_assert(!dereferences<flag>);
static_assert(!adds<view>);
static_assert(dereferences<star>);

int main()
{
	return dereferences<view> + adds<flag> + !dereferences<star> + (*star() != 3);
}
