// __builtin_classify_type in a function body: the number of the class of its
// operand's type, which is not evaluated.
struct S {
    int a;
};
union U {
    int a;
    float b;
};
enum E { First };

static int number_of_int(int a)
{
    return __builtin_classify_type(a);
}

static int number_of_double(double a)
{
    return __builtin_classify_type(a);
}

int main()
{
    S s{};
    U u{};
    int *p = &s.a;
    if (number_of_int(1) != 1 || number_of_double(1.0) != 8)
        return 1;
    if (__builtin_classify_type(p) != 5 || __builtin_classify_type(s) != 12)
        return 2;
    if (__builtin_classify_type(u) != 13 || __builtin_classify_type(First) != 3)
        return 3;
    return 0;
}
