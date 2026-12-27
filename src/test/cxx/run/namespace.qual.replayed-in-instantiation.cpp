/* [namespace.qual]/2: a qualified call in a template is looked up, in the
   instantiation too, in the namespace that the qualifier names and those its
   using-directives nominate: not in the ones around it, whose own function of
   the name hides an unqualified one's (Boost.MPL's assertion_failed<> beside
   Boost.Assert's assertion_failed) */
extern "C" int printf(const char *, ...);

namespace outer
{
int f(const char *, long);
int g(...)
{
    return 100;
}
} // namespace outer

namespace barrier
{
template <bool C> int f(int)
{
    return C ? 1 : 2;
}
template <class T> int g(T)
{
    return 3;
}
} // namespace barrier

namespace outer
{
namespace inner
{
using namespace barrier;
template <class U> int with_arguments()
{
    return inner::f<false>(U());
}
template <class U> int plain()
{
    return inner::g(U());
}
template <class U> int from_outside()
{
    return outer::inner::f<true>(U());
}
struct S {
    template <class U> struct in {
        enum { size = sizeof(inner::f<false>(U())) };
        static int twice()
        {
            return [](auto u) { return inner::g(u); }(U());
        }
    };
};
} // namespace inner
} // namespace outer

namespace alias = outer::inner;
template <class U> int through_alias()
{
    return alias::g(U());
}

/* declared after the templates: not found by them */
namespace outer
{
namespace inner
{
int g(int)
{
    return 200;
}
} // namespace inner
} // namespace outer

int main()
{
    printf("%d %d %d %d %d %d\n", outer::inner::with_arguments<int>(),
           outer::inner::plain<int>(), outer::inner::from_outside<int>(),
           outer::inner::S::in<int>::size == sizeof(int),
           outer::inner::S::in<int>::twice(), through_alias<int>());
    return 0;
}
