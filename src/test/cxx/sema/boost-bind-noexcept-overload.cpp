// Boost boost/bind/bind.hpp via program_options/parsers.cpp:81: bind(R (*)(B1) noexcept, A1)
// is a candidate for a throwing function; [conv.fctptr] converts only the
// other way, so its deduction fails and the generic overload is chosen.
// EXPECT: pass
struct W {};
W f(const int &);

template <class R, class B1, class A1> int bind(R (*)(B1) noexcept, A1)
{
    return 1;
}
template <class F, class A1> long bind(F, A1)
{
    return 0;
}

int main()
{
    return static_cast<int>(bind(f, 1));
}
