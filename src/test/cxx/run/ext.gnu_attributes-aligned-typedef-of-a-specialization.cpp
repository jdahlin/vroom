/* cxx-run-flags: -std=c++20 -fsema2 */
// [ext:gnu_attributes]: an aligned typedef-name of a class template's specialization nothing has completed, and
// of a class defined later (WebCore's Matrix4)
extern "C" int printf(const char *, ...);
template <class T, int N> struct Array { T v[N]; T &operator[](int i) { return v[i]; } };
struct Matrix {
    typedef Array<Array<double, 4>, 4> M __attribute__((aligned(32)));
    double d; M m;
    const M &get() { return m; }
};
struct Later; typedef Later Aligned __attribute__((aligned(32))); struct Later { int i; };
struct Holder { char c; Aligned a; };
int main()
{
    Matrix x{}; x.m[1][2] = 3; Matrix y = x; Matrix::M q = y.get(); q[1][1] = 2;
    printf("%d %d %d %d %g\n", int(alignof(Matrix)), int(sizeof(Matrix)), int(sizeof(Holder)), int(alignof(Aligned)), y.m[1][2] + q[1][1]);
}
