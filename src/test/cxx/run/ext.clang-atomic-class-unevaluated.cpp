// [dcl.type.decltype]/1: decltype of an unparenthesized member access is the
// member's declared type and reads nothing, also for an _Atomic of a class
// (libc++'s __cxx_atomic_load)
extern "C" int printf(const char *, ...);

struct P { int a, b; };
struct S { _Atomic(P) v; };
template <class T, class U> constexpr bool same = false;
template <class T> constexpr bool same<T, T> = true;

int main()
{
    S *s = nullptr;
    static_assert(same<decltype(s->v), _Atomic(P)>, "member");
    printf("%d\n", (int)sizeof(s->v));
}
