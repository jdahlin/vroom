/* [basic.start.static]/2: constant initialization is performed for a
   variable that is constant-initialized, constexpr or not: one made by
   constexpr constructors holds its value before any dynamic initialization
   of an earlier variable (V8's `const Info T<X>::info = Info(sizeof(X))`).
   A mutable member keeps a const object writable. */
/* cxx-run-symbols-differ: clang folds what vcc does not */
struct Info {
    unsigned long size;
    constexpr Info(unsigned long s)
        : size(s)
    {
    }
};
template <typename X>
struct T {
    static const Info info;
    static inline Info in_class{sizeof(X) + 1};
};
template <typename X>
const Info T<X>::info = Info(sizeof(X));
template <typename X>
Info variable_template = Info(sizeof(X) + 2);

struct Early {
    unsigned long sum;
    Early();
};
Early early;

Info braced{7};
Info copied = 8;
Info called(9);
Info array[2] = {1, 2};
struct S {
    static const Info member;
    static inline Info in_class = Info(10);
};
const Info S::member = Info(11);
struct M {
    mutable int x;
    constexpr M(int v)
        : x(v)
    {
    }
};
const M writable(3);

Early::Early()
    : sum(T<int>::info.size + T<int>::in_class.size +
          variable_template<int>.size + braced.size + copied.size +
          called.size + array[0].size + array[1].size + S::member.size +
          S::in_class.size)
{
}

int main()
{
    writable.x++;
    if (writable.x != 4)
        return 2;
    return early.sum != 4 + 5 + 6 + 7 + 8 + 9 + 1 + 2 + 11 + 10;
}
