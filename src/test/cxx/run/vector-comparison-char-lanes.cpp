//% xfail when=os:darwin bug=T-darwin-vtest
// [ext:gnu_vector_size] a comparison of byte vectors, and ! of one, is a
// vector of plain char: its lanes read 255 where char is unsigned
extern "C" int printf(const char *, ...);

typedef unsigned char u8 __attribute__((vector_size(16)));
typedef signed char s8 __attribute__((vector_size(16)));
typedef unsigned char e8 __attribute__((ext_vector_type(8)));

static void type(char) { printf("char "); }
static void type(signed char) { printf("signed char "); }
static void type(unsigned char) { printf("unsigned char "); }

__attribute__((noinline)) void run(u8 q, s8 s, e8 e)
{
    auto m = q > 100;
    type(m[0]);
    printf("%d %d\n", m[0], m[1]);
    auto n = s < 0;
    type(n[0]);
    printf("%d %d\n", n[0], n[1]);
    auto o = e == 3;
    type(o[0]);
    printf("%d %d\n", o[0], o[1]);
    auto z = !q;
    type(z[0]);
    printf("%d %d\n", z[0], z[1]);
    // (the mask kept in a signed char vector)
    s8 kept = q > 100;
    printf("%d %d\n", kept[0], kept[1]);
}

int main()
{
    u8 q = {200, 0};
    s8 s = {-1, 1};
    e8 e = {3, 4};
    run(q, s, e);
}
