/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_vector_size]: the attribute after the parenthesis of a declarator;
   a pseudo-destructor of a vector; a class that converts to a vector as the
   operand of a unary and a conditional operator; scalars whose value is a
   template's (each seen refused before) */
extern "C" int printf(const char *, ...);
int (__attribute__((vector_size(16))) a) = {1, 2, 3, 4};
int (__attribute__((vector_size(16))) *b) = &a;
int (__attribute__((vector_size(16))) d[2]) = {{5}, {6, 7}};
template <class T, int I> struct S {
    T (__attribute__((vector_size(I))) c);
};
static_assert(sizeof a == 16 && sizeof d == 32 && sizeof(S<int, 32>) == 32);
typedef int v4i __attribute__((vector_size(16)));
struct To {
    int n;
    operator v4i() const { return v4i{n, n + 1, n + 2, n + 3}; }
};
typedef short v4s __attribute__((vector_size(8)));
template <int N> v4s scaled(v4s x) { return (x % 5) * N; }
template <class T> void destroyed(T *p)
{
    p->~T();
    (*p).~T();
}
enum Count { one = 1 };
int main(int argc, char **)
{
    S<int, 16> s{a};
    s.c[1] += (*b)[3] + d[1][1];
    printf("%d %d %d\n", s.c[0], s.c[1], d[0][0]);
    To x{10}, y{20};
    v4i chosen = argc > 1 ? x : y;
    v4i minus = -x;
    printf("%d %d %d\n", chosen[2], minus[3], (~y)[0]);
    v4s scaled3 = scaled<3>(v4s{1, 6, 7, 9});
    printf("%d %d %d %d\n", scaled3[0], scaled3[1], scaled3[2], scaled3[3]);
    destroyed(&a);
    printf("%d\n", (a << one)[3]);
}
