/* [ext:clang_c11_noreturn] _Noreturn is a function-specifier in C++ too, on
   any declaration of the function (gnulib's xalloc.h, which gperf includes) */
extern "C" int printf(const char *, ...);
extern "C" _Noreturn void exit(int);

extern "C" {
_Noreturn void die(void);
}
void later();
_Noreturn void later();
void _Noreturn between();

struct member {
    _Noreturn void leaves() const;
    _Noreturn static void leaves_static()
    {
        exit(0);
    }
    _Noreturn virtual void leaves_virtual()
    {
        leaves_static();
    }
};
template <class T> _Noreturn void of_template(T t)
{
    t.leaves();
}

int chosen(int n)
{
    if (n)
        return n + 1;
    die();
}

void die(void)
{
    later();
}
void later()
{
    between();
}
void between()
{
    of_template(member());
}
void member::leaves() const
{
    printf("left\n");
    member().leaves_virtual();
}

int main()
{
    printf("%d\n", chosen(2));
    return chosen(0);
}
