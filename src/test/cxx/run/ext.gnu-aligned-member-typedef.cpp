/* cxx-run-flags: -std=c++20 -fsema2 */
// [ext.gnu] a typedef-name declared with aligned and named through its class
// has the alignment, as one named without
struct Matrix {
    typedef double Element __attribute__((aligned(32)));
    typedef struct {
        double a[4];
    } Rows __attribute__((aligned(64)));
    static double first(const Rows &r) { return r.a[0]; }
};
static double second(const Matrix::Rows &r)
{
    Matrix::Rows copy = r;
    return copy.a[1];
}
struct Holder {
    char c;
    Matrix::Element e;
    Matrix::Element *p;
};
template <class M> struct Dependent {
    char c;
    typename M::Element e;
};

int main()
{
    Matrix::Rows r = {{1, 2, 3, 4}};
    if (Matrix::first(r) != 1 || second(r) != 2)
        return 1;
    if (alignof(Matrix::Rows) != 64 || alignof(Matrix::Element) != 32)
        return 2;
    if (alignof(Holder) != 32 || sizeof(Holder) != 64)
        return 3;
    return alignof(Dependent<Matrix>) != 32;
}
