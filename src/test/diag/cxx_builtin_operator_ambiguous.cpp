/* diag-differs: clang adds notes listing every built-in candidate */
// [over.match.best]/2, [over.ics.rank]/3.3: the conversions of S through
// operator int and operator double are indistinguishable, and both have a
// built-in operator+ candidate
struct S {
    operator int();
    operator double();
};
int f(S s) { return s + 1; }
