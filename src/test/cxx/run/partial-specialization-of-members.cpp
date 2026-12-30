/* Partial specializations by a member template of the class template around
   (GCC's template/ttp41.C) and ordered by `const T::x` (template/partial12.C);
   T{} of a deleted destructor is a substitution failure (cpp0x/sfinae17.C). */
template <class T> struct Outer {
    template <class U> struct Mine {};
    template <class U> struct Other {};
    template <template <class> class TT, class U> struct Chosen {
        static constexpr int which = 0;
    };
    template <class U> struct Chosen<Mine, U *> {
        static constexpr int which = 1;
    };
    template <class U> struct Chosen<Mine, const U *> {
        static constexpr int which = 2;
    };
};
using In = Outer<int>;
static_assert(In::Chosen<In::Mine, int>::which == 0);
static_assert(In::Chosen<In::Mine, int *>::which == 1);
static_assert(In::Chosen<In::Mine, const int *>::which == 2);
static_assert(In::Chosen<In::Other, int *>::which == 0);
static_assert(In::Chosen<Outer<char>::Mine, int *>::which == 0);

template <class T> struct Empty {
    typedef void type;
};
template <class T, class V = void> struct Element {
    static constexpr int which = 0;
};
template <class T> struct Element<T, typename Empty<typename T::member>::type> {
    static constexpr int which = 1;
};
template <class T>
struct Element<T const, typename Empty<typename T::member>::type> {
    static constexpr int which = 2;
};
struct Has {
    typedef int member;
};
static_assert(Element<int>::which == 0);
static_assert(Element<Has>::which == 1);
static_assert(Element<const Has>::which == 2);

struct Undestroyable {
    ~Undestroyable() = delete;
};
struct Plain {
    int value;
};
template <class T, class = decltype(T{})> static char made(int);
template <class> static int made(...);
static_assert(sizeof(made<Plain>(0)) == 1);
static_assert(sizeof(made<Undestroyable>(0)) == sizeof(int));
static_assert(sizeof(made<Undestroyable[2]>(0)) == sizeof(int));
template <class T, class = decltype(new T{})> static char allocated(int);
template <class> static int allocated(...);
static_assert(sizeof(allocated<Undestroyable>(0)) == 1);

int main()
{
    return 0;
}
