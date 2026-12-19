/* cxx-run-flags: -std=c++17 */
/* [ext:gnu_complex]: a double converts to _Complex double (a Conversion), so a
   constructor taking one does not make a copy-initialization from a double
   unknown: the (double, double) constructor, an exact match, is chosen
   (boost python's `return PyFloat_AS_DOUBLE(x)` as a std::complex<double>) */
struct Pair {
    double re, im;
    Pair(double r = 0, double i = 0) : re(r), im(i) {}
    Pair(const _Complex double c) : re(__real__ c), im(__imag__ c) { re = -1; }
};
static inline double get(int x) { return x; }
static Pair make(int x) { return get(x); }
int main() { return make(3).re == 3.0 && make(3).im == 0.0 ? 0 : 1; }
