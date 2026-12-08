/* [ext:clang_atomic] _Atomic objects of 4 and 8 bytes, and
   [ext:gnu_complex] objects, parameters and results. */
static int values[4] = {1, 2, 3, 4};

static int atomics(int k)
{
    _Atomic int count = k;
    _Atomic(long) big = 1;
    _Atomic(double) real = 1.5;
    int *_Atomic at = values;
    count += 4;
    count -= 1;
    int before = count++;
    int after = ++count;
    int last = count--;
    --count;
    big = big + count;
    big += k;
    real = real * 4;
    at++;
    ++at;
    int *old = at--;
    int stored = (count = 20);
    if (before != k + 3 || after != k + 5 || last != k + 5)
        return 1;
    if (big != 1 + (k + 3) + k || real != 6.0)
        return 2;
    if (*at != 2 || *old != 3 || stored != 20 || count != 20)
        return 3;
    return 0;
}

static _Complex double make(double a, double b)
{
    return __builtin_complex(a, b);
}
static _Complex float swapped(_Complex float z)
{
    return __builtin_complex(__imag__ z, __real__ z);
}
static double nine(double a, double b, double c, double d, double e, double f,
                   double g, _Complex double z, double h)
{
    return a + b + c + d + e + f + g + __real__ z * 100 + __imag__ z * 1000 + h;
}

static int complexes(double k)
{
    _Complex double z = make(k, 2 * k);
    _Complex double same = z, zero = {};
    _Complex double copy = __builtin_conj(same);
    __real__ zero = 7;
    _Complex float f = swapped(__builtin_complex(1.0f, 2.0f));
    if (__real__ z != k || __imag__ z != 2 * k || __imag__ copy != -2 * k)
        return 4;
    if (__real__ zero != 7 || __imag__ zero != 0)
        return 5;
    if (__real__ f != 2 || __imag__ f != 1)
        return 6;
    if (nine(1, 1, 1, 1, 1, 1, 1, z, 1) != 8 + 100 * k + 2000 * k)
        return 7;
    if (__imag__ make(1, k) != k)
        return 8;
    return 0;
}

int main()
{
    volatile int k = 3;
    if (int r = atomics(k))
        return r;
    return complexes(k);
}
