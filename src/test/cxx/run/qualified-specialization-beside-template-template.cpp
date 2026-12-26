/* [temp.arg.template]/1, [temp.deduct]/8: a qualified template-id names a class, no class template:
   the function template with a template template-parameter is no candidate (fuzztest's ContainerOf) */
extern "C" int printf(const char *, ...);
namespace lib {
template <class T, class A = int> struct vector { using value_type = T; };
struct operators { int operator+(int) const; };
}
template <class T, class Inner> int container(Inner) { return 1; }
template <template <class, class...> class T, class Inner, class C = T<Inner>> int container(Inner) { return 2; }
template <template <class, class...> class T> int only(int) { return 3; }
template <auto V> int only(long) { return 4; }
template <class Inner> int vector_of(Inner inner) { return container<lib::vector<Inner>>(inner); }
struct Outer { template <class T> struct Member { using value_type = T; }; };
template <class O> int dependent(O) { return container<typename O::template Member<char>>(1); }
int main()
{
    printf("%d %d %d %d", container<lib::vector<int>>(1), container<lib::vector>(1), vector_of('a'),
           container<::lib::vector<char, long>>(2));
    printf(" %d %d %d\n", dependent(Outer()), container<Outer::Member>(1),
           only<&lib::operators::operator+>(0));
}
