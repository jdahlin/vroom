//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
// [temp.class.spec], [temp.expl.spec], [temp.explicit]: variable templates and
// their partial and explicit specializations, at namespace scope and as
// members of classes and class templates.
template <class T> constexpr bool is_ptr = false;
template <class T> constexpr bool is_ptr<T *> = true;
template <> constexpr bool is_ptr<int> = true;
static_assert(is_ptr<int *> && !is_ptr<long> && is_ptr<int>);
template <class A, class B> inline constexpr bool same = false;
template <class A> inline constexpr bool same<A, A> = true;
template <class A> inline constexpr int same<A *, A *> = 7;
static_assert(same<int, int> && !same<int, long> && same<int *, int *> == 7);
template <class T> T v = 3;
template <> int v<int> = 5;
template <> long v<char> = 9;
template long v<long>;
extern template short v<short>;
template <class... A> inline const int count = sizeof...(A);
template <class A> inline const int count<A, A> = 100;
template <class T> concept big = sizeof(T) > 4;
template <class T> constexpr int k = 1;
template <big T> constexpr int k<T> = 2;
static_assert(k<int> == 1 && k<long> == 2);
struct S { int x = 4; S() {} };
template <class T> S obj;
struct M { template <class T> static constexpr int m = 1; template <class T> static constexpr int m<T *> = 2; template <class T> static const int c = sizeof(T); };
static_assert(M::m<int> == 1 && M::m<int *> == 2 && M::c<char> == 1);
template <class T> struct G { template <class U> static constexpr int m = sizeof(T) + sizeof(U); template <class U> static constexpr int m<U *> = sizeof(T); };
static_assert(G<int>::m<char> == 5 && G<long>::m<char *> == 8);
template <class T> int late;
template <class T> const void *self = &self<T>;
int main() {
    if (v<int> != 5 || v<char> != 9 || v<unsigned> != 3u) return 1;
    if (count<int, int> != 100 || count<int, long, int> != 3) return 2;
    v<unsigned> = 8; if (v<unsigned> != 8) return 3;
    if (late<int>++ != 0) return 4;
    if (self<int> != &self<int>) return 5;
    return 0;
}
