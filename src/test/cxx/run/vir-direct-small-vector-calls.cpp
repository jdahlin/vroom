// Vectors of 4 and 2 bytes as parameters and results.
extern "C" int printf(const char *, ...);
typedef unsigned char v4qi __attribute__((vector_size(4)));
typedef short v2hi __attribute__((vector_size(4)));
typedef signed char v2qi __attribute__((vector_size(2)));
typedef int v1si __attribute__((vector_size(4)));

__attribute__((noinline)) v4qi twice(v4qi v) { return v + v; }
__attribute__((noinline)) v2hi add(v2hi a, v2hi b) { return a + b; }
__attribute__((noinline)) v2qi neg(v2qi v) { return -v; }
__attribute__((noinline)) v1si inc(int n, v1si v) { return v + n; }

int main()
{
    v4qi a = twice(v4qi{1, 2, 3, 200});
    v2hi b = add(v2hi{1000, -2}, v2hi{3, 4});
    v2qi c = neg(v2qi{5, -6});
    v1si d = inc(7, v1si{35});
    printf("%d %d %d %d %d %d %d %d %d\n", a[0], a[1], a[2], a[3], b[0], b[1],
           c[0], c[1], d[0]);
}
