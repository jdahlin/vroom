// std: c++20
// [temp.alias]/2: an alias template-id is equivalent to the associated type:
// a parameter written with one whose type names no template parameter deduces
// nothing, and the argument converts to it; [temp.alias]/3: a substitution
// failure among its arguments still removes the candidate
template <class Key> struct set {
	using key_type = Key;
	template <class K> using key_arg = key_type;
	template <class K = key_type> int find(const key_arg<K> &key)
	{
		return key != nullptr;
	}
};

template <class...> using voided = int;
template <class T> int pick(voided<typename T::type> v, T)
{
	return v + 1;
}
template <class T> int pick(long v, T)
{
	return static_cast<int>(v) + 2;
}
struct has {
	using type = int;
};
struct has_not {
};

template <class K> using always = long;
template <class K = int> long widen(const always<K> &v)
{
	return v;
}

struct P;

int look(set<P *> &s, P *const &p)
{
	return s.find(p);
}

int main()
{
	set<P *> s;
	if (look(s, nullptr) != 0 || s.find(nullptr) != 0)
		return 1;
	if (widen(7) != 7)
		return 2;
	if (pick(1, has()) != 2)
		return 4;
	if (pick(1, has_not()) != 3)
		return 3;
	return 0;
}
