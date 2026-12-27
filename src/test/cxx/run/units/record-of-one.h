/* record-of-one.h: records of one scalar, by value between C and C++. */
#ifdef __cplusplus
#define FLAG bool
extern "C" {
#else
#define FLAG _Bool
#endif
struct Int {
    int v;
};
struct Int int_echo(int before, struct Int given, int after);
struct Char {
    char v;
};
struct Char char_echo(int before, struct Char given, int after);
struct Short {
    short v;
};
struct Short short_echo(int before, struct Short given, int after);
struct Flag {
    FLAG v;
};
struct Flag flag_echo(int before, struct Flag given, int after);
struct Pointer {
    const char *v;
};
struct Pointer pointer_echo(int before, struct Pointer given, int after);
struct IntArray {
    int v[1];
};
struct IntArray intarray_echo(int before, struct IntArray given, int after);
struct Long {
    long v;
};
struct Long long_echo(int before, struct Long given, int after);
struct Wide {
    long long v;
};
struct Wide wide_echo(int before, struct Wide given, int after);
struct Bits {
    int v : 5;
};
struct Bits bits_echo(int before, struct Bits given, int after);
struct Float {
    float v[1];
};
struct Float float_echo(int before, struct Float given, int after);
struct Double {
    double v;
};
struct Double double_echo(int before, struct Double given, int after);
struct Inner {
    struct Int v;
};
struct Inner inner_echo(int before, struct Inner given, int after);
struct Huge {
    __int128 v;
};
struct Huge huge_echo(int before, struct Huge given, int after);
struct Pair {
    int v, w;
};
struct Pair pair_echo(int before, struct Pair given, int after);
struct Function {
    int (*v)(int);
};
struct Function function_echo(int before, struct Function given, int after);
extern int seen;
int twice(int x);
#ifdef __cplusplus
}
#endif
