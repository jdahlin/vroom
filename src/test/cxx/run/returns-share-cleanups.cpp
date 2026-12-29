//% flags -fexceptions
/* The ways out of a scope to one place (returns, breaks, continues, gotos) destroy its objects on one path:
   each still destroys what it had made, in the opposite order, once, and returns its own value.
   ([stmt.jump]/2, [class.copy.elision]/1.1, [class.dtor]/14, [except.ctor]/1.) */
extern "C" int printf(const char *, ...);
struct Noisy {
    int n;
    explicit Noisy(int n) : n(n) { printf("+%d ", n); }
    Noisy(const Noisy &other) : n(other.n + 100) { printf("c%d ", n); }
    ~Noisy() { printf("-%d ", n); }
};
struct Big { long a, b, c; };
struct Pair { int x, y; };

int depths(int k)
{
    Noisy a(1);
    if (k == 0)
        return 10;
    Noisy b(2);
    if (k == 1)
        return 11;
    {
        Noisy c(3);
        if (k == 2)
            return 12;
        if (k == 3)
            goto out;
    }
    if (k == 4)
        return a.n + b.n;
    Noisy(4);
    return 13;
out:
    return 14;
}
int loops(int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++) {
        Noisy a(i);
        if (i == 1)
            continue;
        for (;;) {
            Noisy b(10 + i);
            if (i == 2)
                break;
            if (i == 4)
                return sum;
            sum += i;
            if (sum > 0 || i == 0)
                break;
        }
        switch (Noisy s(20); i) {
        case 3: {
            Noisy t(30);
            if (n == 7)
                break;
            continue;
        }
        default:
            break;
        }
        sum += 100;
    }
    return -sum;
}
/* one return makes the result object, another is the variable in it */
Noisy elided(int k)
{
    Noisy result(5);
    Noisy other(6);
    if (k == 0)
        return result;
    result.n = 7;
    return result;
}
Noisy both(int k)
{
    Noisy other(6);
    if (k == 0)
        return Noisy(8);
    Noisy last(9);
    if (k == 1)
        return other;
    return last;
}
Big big(int k)
{
    Noisy a(1);
    if (k)
        return {1, 2, 3};
    return {4, 5, 6};
}
Pair pair(int k)
{
    Noisy a(1);
    if (k)
        return {1, 2};
    Pair p = {3, 4};
    return p;
}
int &reference(int k)
{
    static int x = 1, y = 2;
    Noisy a(1);
    if (k)
        return x;
    return y;
}
float number(int k)
{
    Noisy a(1);
    if (k)
        return 1.5f;
    return -2.5f;
}
bool flag(int k)
{
    Noisy a(1);
    if (k)
        return true;
    return false;
}
void nothing(int k)
{
    Noisy a(1);
    if (k == 0)
        return;
    Noisy b(2);
    if (k == 1)
        return nothing(0);
    printf("end ");
}
/* the members of the object after the body's objects, on every way */
struct Whole {
    Noisy member;
    int k;
    ~Whole()
    {
        if (k == 0)
            return;
        Noisy local(41);
        if (k == 1)
            return;
        printf("body ");
    }
};
int conditional(int k)
{
    const Noisy &r = k ? Noisy(50) : Noisy(51);
    if (k == 2)
        return r.n;
    return ({ Noisy t(52); if (k == 1) return 53; t.n; });
}
/* the value is read before the destructors run */
struct Changes {
    int &to;
    ~Changes() { to = 99; }
};
int before(int k)
{
    int value = k;
    Changes c{value};
    if (k > 5)
        return value;
    return value + 1;
}
int catches(int k)
{
    Noisy a(1);
    try {
        Noisy b(2);
        if (k == 0)
            return 60;
        if (k == 1)
            throw k;
        Noisy c(3);
        if (k == 2)
            throw 2.0;
    } catch (int) {
        Noisy h(4);
        return 61;
    } catch (...) {
        if (k == 2)
            return 62;
    }
    return 63;
}
struct Throws {
    ~Throws() noexcept(false) { throw 7; }
};
int thrown(int k)
{
    try {
        Noisy a(1);
        Throws t;
        Noisy b(2);
        if (k)
            return 70;
        return 71;
    } catch (int n) {
        return n + k;
    }
}

int main()
{
    for (int k = 0; k < 6; k++)
        printf("= %d\n", depths(k));
    for (int n = 0; n < 8; n++)
        printf("= %d\n", loops(n));
    for (int k = 0; k < 2; k++) {
        int n = elided(k).n;
        printf("= %d\n", n);
    }
    for (int k = 0; k < 3; k++) {
        int n = both(k).n;
        printf("= %d\n", n);
    }
    for (int k = 0; k < 2; k++) {
        Big g = big(k);
        Pair p = pair(k);
        printf("= %ld %ld %ld %d %d\n", g.a, g.b, g.c, p.x, p.y);
        int r = reference(k);
        double d = number(k);
        bool f = flag(k);
        printf("= %d %g %d\n", r, d, f);
    }
    for (int k = 0; k < 3; k++) {
        nothing(k);
        printf("\n");
        {
            Whole w{Noisy(40), k};
        }
        printf("\n= %d\n", conditional(k));
    }
    printf("= %d %d\n", before(3), before(6));
    for (int k = 0; k < 4; k++)
        printf("= %d\n", catches(k));
    for (int k = 0; k < 2; k++)
        printf("= %d\n", thrown(k));
}
