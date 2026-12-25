//% flags -fvir-cxx=only
/* [except.pre]/1: function-try-blocks on a function, a constructor with a
   ctor-initializer and a destructor, on the normal path: the body runs, the
   members are constructed and destroyed once ([except.handle]/11: the
   parameters are in scope in the handlers) */
//% flags -fexceptions
static int live, made;
struct M {
    int v;
    M(int x) : v(x)
    {
        live++;
        made++;
    }
    ~M() { live--; }
};
struct C {
    M a, b;
    C(int k) try : a(k), b(k + 1) {
        a.v += 10;
    } catch (...) {
        k = -1;
    }
    ~C() try { b.v = 0; } catch (...) {
    }
};
static int twice(int x)
try {
    return 2 * x;
} catch (int e) {
    return x + e;
}
int main()
{
    if (twice(21) != 42)
        return 1;
    {
        C c(1);
        if (c.a.v != 11 || c.b.v != 2 || live != 2)
            return 2;
    }
    if (live != 0 || made != 2)
        return 3;
    return 0;
}
