/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.ctor], [class.base.init], [class.default.ctor]: constructors and
   ctor-initializers ill-formed; clang's messages */
struct NoDefault {
    NoDefault(int);
};
struct Member {
    NoDefault m;
    Member() {}
};
struct Base : NoDefault {
    Base() {}
};
struct Twice {
    int a;
    Twice() : a(1), a(2) {}
};
struct Stranger {
    int a;
    Stranger() : b(1) {}
};
struct Implicit {
    NoDefault m;
};
void deleted() { Implicit i; }
void none() { NoDefault n; }
struct Two {
    Two(int, int);
    Two(int *);
};
void wrong() { Two t(1); }
int f() : f() { return 0; }
