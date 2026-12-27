/* classes with an _Atomic member by value across compilers (abi/atomic_records, which is C) */
struct One {
    _Atomic(int) a;
};
struct Mixed {
    _Atomic(int) a;
    long t;
};
struct Derived : One {
    int k;
};
struct Elements {
    int b;
    _Atomic(int) s[2];
};
long take(int k, One a, Mixed b, Derived c, Elements d, _Atomic(int) e, int last);
Mixed give(int k);
long sum(int n, ...);
