/* No field has a variable length array's type: its size, and the structure's,
   would be taken for 0. */
int f(int n)
{
    typedef int T[n];
    struct { int a[n]; } s;
    struct { int a[3][n]; int b; } t;
    union { int (*p)[n]; } u;
    struct { T a; } v;
    struct { int (*f)(int (*)[n]); } fine;
    return sizeof s + sizeof t + sizeof u + sizeof v + sizeof fine;
}
