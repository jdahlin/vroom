/* diag-differs: clang names the member and the class */
struct S {
    int a;
};
int f(S s) { return s.b; }
