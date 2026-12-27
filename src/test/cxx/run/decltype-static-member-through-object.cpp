// [dcl.type.decltype]/1: decltype of obj.kSize, a static data member named through an object
template <class A, class B> struct Same { static constexpr bool value = false; };
template <class A> struct Same<A, A> { static constexpr bool value = true; };
struct SH { static constexpr unsigned kSize = 32; static int counter; int x; };
int SH::counter = 0;
SH make() { return SH{}; }
int main()
{
    SH h{};
    SH *p = &h;
    static_assert(Same<decltype(h.kSize), const unsigned>::value);
    static_assert(Same<decltype(p->kSize), const unsigned>::value);
    static_assert(Same<decltype(make().counter), int>::value);
    static_assert(Same<decltype((h.counter)), int &>::value);
    return h.kSize == 32 ? 0 : 1;
}
