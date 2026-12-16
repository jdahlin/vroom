/* More shapes harfbuzz needs. */
extern "C" int printf(const char *, ...);

/* a conversion function template beside a conversion to a class still
   gives the built-in candidates */
struct D {};
struct C {
    const char *p;
    operator D() const { return D(); }
    template <class U> operator U *() const { return p; }
};

/* a function declared after a template, in a namespace a using-directive
   names, is not in its definition's lookup */
struct S { int x; };
enum E { A };
static inline E operator&(E l, E) { return l; }
namespace OT {
namespace L {
using namespace OT;
template <class T> bool has_address(T c) { return &c != nullptr; }
}
enum F { B };
static inline F operator&(F l, F) { return l; }
}

/* the distance between members through a null pointer in a static
   initializer */
struct T { unsigned char a[2]; unsigned char b[300]; unsigned char c; };
#define DISTANCE(f, t) \
    ((unsigned)((char *)(&((T *)0)->t) - (char *)(&((T *)0)->f)))
static const unsigned char table[] = {
    (unsigned char)(DISTANCE(a, c) >> 8),
    (unsigned char)(DISTANCE(a, c) & 0xFFu),
};
static long distance = (char *)&((T *)0)->c - (char *)&((T *)0)->b;

int main()
{
    static const char text[] = "x";
    C c{text};
    printf("%d %d\n", c == (const char *)text, OT::L::has_address(S{1}));
    printf("%d %d %ld\n", table[0], table[1], distance);
}
