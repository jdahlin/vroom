// [over.over]/5: of the function template specializations an overload
// set's address may be, the one whose template is more specialized than
// the others' is selected (T h1(T) over R h1(A1)); a function that does
// not have the target's type is none.
template <typename T> T h1(T x) { return x + 1; }
template <typename R, typename A1> R h1(A1 x) { return static_cast<R>(x) + 100; }
int h1(char) { return 1000; }

static int ha(int (*fp)(int)) { return fp(5); }
static double hb(double (*fp)(double)) { return fp(0.5); }

int main()
{
    if (ha(h1) != 6)
        return 1;
    if (hb(h1) != 1.5)
        return 2;
    return 0;
}
