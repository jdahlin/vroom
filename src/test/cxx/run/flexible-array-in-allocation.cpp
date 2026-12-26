/* cxx-run-flags: -std=c++20 -w */
/* [expr.new]/8, [ext:gnu_flexible_array]: a flexible array member read in an array bound, which is asked for as a
   constant */
struct Sizes {
    int count;
    int data[];
};
/* (a global one, whose storage the evaluation knows) */
static Sizes known = {2, {1, 2, 3}};
static unsigned long *of_known()
{
    return new unsigned long[known.data[1]]();
}
static unsigned long *made(const Sizes &s)
{
    return new unsigned long[s.data[1]];
}
static unsigned long *made(const Sizes *s)
{
    return new unsigned long[s->data[1]]();
}
alignas(Sizes) static char storage[sizeof(Sizes) + 2 * sizeof(int)];
int main()
{
    Sizes *s = reinterpret_cast<Sizes *>(storage);
    s->data[1] = 3;
    unsigned long *a = made(*s), *b = made(s);
    unsigned long *c = of_known();
    a[2] = 0;
    int sum = a[2] + b[2] + c[1];
    delete[] c;
    delete[] a;
    delete[] b;
    return sum;
}
