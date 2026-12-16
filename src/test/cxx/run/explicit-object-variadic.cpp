/* cxx-run-flags: -std=c++23 */
// [dcl.fct]/6: an explicit object parameter before an ellipsis
#include <cstdarg>
struct S {
    int sum(this const S &self, int n, ...)
    {
        va_list ap;
        va_start(ap, n);
        int t = self.base;
        for (int i = 0; i < n; i++)
            t += va_arg(ap, int);
        va_end(ap);
        return t;
    }
    int base;
};
int main() { S s{10}; return s.sum(3, 1, 2, 3) == 16 && S{1}.sum(0) == 1 ? 0 : 1; }
