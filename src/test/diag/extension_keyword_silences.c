/* diag-flags: -std=gnu11 -pedantic */
/* __extension__ silences every extension diagnostic of its operand or declaration,
   and nothing after it (glibc's assert is one, lz4 is built with -pedantic-errors) */
#define CHECK(x) ((void)sizeof((x) ? 1 : 0), __extension__({ if (x) ; else g(1); }))
#define BARE(x) ({ if (x) ; else g(1); })
int g(int x);
__extension__ struct quiet {
    int zero[0];
};
struct member {
    int n;
    __extension__ int zero[0];
};
struct loud {
    int n;
    int zero[0];
};
int f(int x)
{
    __extension__ int none[0];
    int warned[0];
    CHECK(x > 0);
    BARE(x > 0);
    return __extension__(({ x; })) + ({ x; });
}
