/* The value of a statement expression that ends with an array or a function is its address, as the kernel's
   modpost.c has it: match(s, ({ static const char *const patterns[] = {...}; patterns; })). */
extern void abort(void);
typedef int Function(int);
static int twice(int x) { return 2 * x; }
__attribute__((noinline)) static int second(const int *p) { return p[1]; }

int main(void)
{
    static const int other[] = {3, 4};
    for (int k = 0; k < 2; k++) {
        if (second(k ? ({ static const int q[] = {1, 2}; q; }) : other) != (k ? 2 : 4))
            abort();
        if (second((k, ({ extern const int outside[]; outside; }))) != 6)
            abort();
    }
    if (({ static const int q[] = {7, 8}; q; })[1] != 8 || *({ "text" + 1; }) != 'e' || ({ "text"; })[2] != 'x')
        abort();
    Function *f = ({ twice; });
    if (f(4) != 8 || ({ twice; })(5) != 10)
        abort();
    ({ other; });
    _Static_assert(sizeof(({ other; })) == sizeof(int *), "");
    return 0;
}

const int outside[] = {5, 6};
