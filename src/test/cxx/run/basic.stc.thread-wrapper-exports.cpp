/* cxx-run-xfail: x86-64 -O0 symbols differ from clang's (TODO.md: C++ x86-64 -O0 symbol attributes) */
/* cxx-run-xfail-levels: 0 */
/* [basic.stc.thread] [impl.clang] _ZTW for each exported namespace-scope
   thread_local, constant-initialized ones too, and a reference's wrapper
   returning what it refers to */
extern "C" int printf(const char *, ...);

int object = 5;
int &pick() { return object; }
int seven = 7;
int late() { return seven; }

thread_local int constant = 1;
thread_local int zero;
constinit thread_local int initialized_early = 2;
thread_local int &bound = object;
thread_local int &chosen = pick();
thread_local int dynamic = pick() + 1;
inline thread_local int shared = 3;
inline thread_local int shared_dynamic = late();
template <class T> thread_local int each = 4;
template <class T> struct Holder {
    static thread_local int member;
};
template <class T> thread_local int Holder<T>::member = 7;
struct S {
    static thread_local int member;
    static thread_local int &reference;
};
thread_local int S::member = 8;
thread_local int &S::reference = pick();

int main()
{
    chosen += 1;
    bound += 10;
    S::reference += 100;
    printf("%d %d %d %d %d\n", constant, zero, initialized_early, bound, chosen);
    printf("%d %d %d %d\n", dynamic, shared, shared_dynamic, object);
    printf("%d %d %d %d\n", each<int>, Holder<int>::member, S::member,
           S::reference);
    return &chosen != &object;
}
