// eh-std: -std=c++14
/* [except.pre]/1 function-try-blocks, [except.handle]/14: a constructor's handler rethrows once the
   bases and members are destroyed; [except.ctor]/3: the fully constructed members and bases destroyed
   in reverse order; [expr.new]/25: the class's deallocation function frees the storage when the
   constructor throws; dynamic exception specifications as clang accepts them ([except.spec]) */
extern "C" int printf(const char *, ...);
static int log_[32], n;
struct M {
    int id;
    M(int i) : id(i)
    {
        if (i == 99)
            throw i;
        log_[n++] = i;
    }
    ~M() { log_[n++] = -id; }
};
struct B {
    B() { log_[n++] = 1; }
    ~B() { log_[n++] = -1; }
};
struct C : B {
    M a, b, c;
    C(int k) try : a(2), b(k), c(3) {
        log_[n++] = 10;
        if (k == 5)
            throw 5.0;
    } catch (int e) {
        log_[n++] = 100 + (e == 99);
    } catch (double) {
        log_[n++] = 200;
    }
    ~C() { log_[n++] = -10; }
};
/* [except.handle]/14: flowing off the end of a destructor's handler rethrows too */
struct D {
    ~D() noexcept(false) try { throw 7; } catch (int) {
        log_[n++] = 300;
    }
};
int f(int x)
try {
    if (x)
        throw x;
    return 1;
} catch (int e) {
    return e + 40;
}
void g(int &r)
try {
    throw 3;
} catch (int e) {
    r = e;
}
void h() noexcept(false) { throw 4; }
void dyn() throw(int) { throw 6; }
void nothrow_old() throw() {}
static int frees;
static char storage[64];
struct P {
    int x;
    P(int k)
    {
        if (k)
            throw 9;
        x = 1;
    }
    static void *operator new(unsigned long) { return storage; }
    static void operator delete(void *, unsigned long) { frees++; }
};
static bool same(const int *want, int count)
{
    if (n != count)
        return false;
    for (int i = 0; i < count; i++)
        if (log_[i] != want[i]) {
            printf("%d: %d, expected %d\n", i, log_[i], want[i]);
            return false;
        }
    return true;
}
int main()
{
    int r = 0;
    if (f(0) != 1 || f(2) != 42)
        return 1;
    g(r);
    if (r != 3)
        return 2;
    try {
        C c(99);
        return 3;
    } catch (int e) {
        if (e != 99)
            return 4;
    }
    /* B, a(2), then b throws: a and B destroyed, the handler, rethrown */
    int want[] = {1, 2, -2, -1, 101};
    if (!same(want, 5))
        return 5;
    n = 0;
    try {
        C c(5);
        return 6;
    } catch (double) {
    }
    int want2[] = {1, 2, 5, 3, 10, -3, -5, -2, -1, 200};
    if (!same(want2, 10))
        return 7;
    n = 0;
    try {
        D d;
    } catch (int e) {
        if (e != 7)
            return 13;
    }
    int want3[] = {300};
    if (!same(want3, 1))
        return 14;
    try {
        h();
    } catch (int e) {
        if (e != 4)
            return 8;
    }
    try {
        dyn();
    } catch (int e) {
        if (e != 6)
            return 9;
    }
    nothrow_old();
    try {
        new P(1);
        return 10;
    } catch (int) {
    }
    if (frees != 1)
        return 11;
    P *p = new P(0);
    if (p->x != 1)
        return 12;
    return 0;
}
