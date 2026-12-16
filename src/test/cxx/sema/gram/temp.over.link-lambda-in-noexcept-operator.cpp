// A lambda in a noexcept operator within a parameter type is part of the
// signature: the two are distinct templates.
template <class T>
void f(decltype(noexcept([] { return true; }()), T{}))
{
}

template <class T>
void f(decltype(noexcept([] { return true; }()), T{}))
{
}
