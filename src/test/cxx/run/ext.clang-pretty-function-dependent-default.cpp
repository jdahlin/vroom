/* cxx-run-flags: -std=c++20 */
// [ext:clang_predefined_names]: a trailing argument is left out when the first template-id naming the class left it out, or it is
// the default by structure.  A default that is neither is not instantiated for it: LLVM's SmallVector<T, N> asserts in its default that T is small
extern "C" int puts(const char *);
template <class T> struct Default { static_assert(sizeof(T) <= 256, "T is big"); static constexpr unsigned value = 1; };
template <class T, unsigned N = Default<T>::value> struct Small { T t[N]; };
template <class T, unsigned N = sizeof(T)> struct Bytes {};
template <class T, unsigned N = 3> struct Three {};
template <int N, int M = N> struct Pair {};
template <class T> struct Id { using type = T; };
template <class T, class U = typename Id<T>::type> struct Named {};
template <class T, class U = T *> struct Pointer {};
template <class T, class U = Id<T> &> struct Reference {};
template <class T, class U = T()> struct Function {};
template <class T, class U = T[2]> struct Array {};
struct Big { char c[672]; };
template <class T> void f() { puts(__PRETTY_FUNCTION__); }
template <class T> void within() { f<Small<T, 8>>(); f<Bytes<T>>(); f<Bytes<T *, 8>>(); f<Named<T *>>(); }

int main()
{
    f<Small<Big, 8>>(); f<Small<int>>(); f<Small<int, 2>>();
    f<Bytes<int>>(); f<Three<int>>(); f<Three<int, 4>>(); f<Pair<2>>(); f<Pair<2, 3>>();
    f<Named<int>>(); f<Pointer<int>>(); f<Pointer<int, int>>(); f<Reference<int>>(); f<Function<int>>(); f<Array<int>>();
    f<Bytes<char, 1>>(); f<Bytes<char>>(); f<Named<char, char>>(); f<Three<char, 3>>(); f<Pointer<char, char *>>();
    within<short>(); within<Big>();
}
