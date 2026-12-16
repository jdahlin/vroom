/* cxx-run-flags: -std=c++23 */
// [dcl.fct]/6: an explicit object parameter before an ellipsis
struct S {
    int sum(this const S &self, int n, ...)
    {
        __builtin_va_list ap;
        __builtin_va_start(ap, n);
        int t = self.base;
        for (int i = 0; i < n; i++)
            t += __builtin_va_arg(ap, int);
        __builtin_va_end(ap);
        return t;
    }
    // [dcl.fct]/21: after a declarator-id the ... is C's, no pack
    int first(this auto self...) { return self.base; }
    int base;
};
int second(auto x...) { return x + 1; }
int main() { S s{10}; return s.sum(3, 1, 2, 3) == 16 && S{1}.sum(0) == 1 && s.first(1, 2) == 10 &&
                   second(2, 3) == 3
               ? 0
               : 1; }
