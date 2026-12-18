// Boost boost/asio/async_result.hpp:516: a pointer-to-member template argument
// that depends on a template parameter (&Derived<T>::initiate against
// void (Base::*)()), the has-member idiom.
// EXPECT: pass
struct Base { void initiate(); };
template <typename T> struct Derived : T, Base {};
template <typename T, T> struct Check {};
template <typename> char (&helper(...))[2];
template <typename T> char helper(Check<void (Base::*)(), &Derived<T>::initiate> *);
struct Plain {};
struct WithInit { void initiate(); };
static_assert(sizeof(helper<Plain>(0)) == 1, "no own initiate: ambiguity-free, &Derived::initiate is Base's");
static_assert(sizeof(helper<WithInit>(0)) != 1, "own initiate makes the name ambiguous");
int main() {}
