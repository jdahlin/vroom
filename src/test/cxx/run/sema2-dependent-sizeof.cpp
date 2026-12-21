/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.dep.constexpr]/3 sizeof and alignof of a dependent type
   or a type-dependent expression: in a default template-argument, in a
   member function of a class template and in a function template,
   measured at instantiation.  The exit status is the number of wrong
   values */
template <class T, class U = T, int N = sizeof(U)> struct Pair {
    T t;
    U u;
    int size() const { return N; }
    int bytes() const { return sizeof(T) + sizeof(U); }
};
template <class T> unsigned long size_of(T x) { return sizeof x + alignof(T); }
int main() {
    int wrong = 0;
    Pair<char> a;
    wrong += a.size() != 1;
    Pair<char, int> b;
    wrong += b.size() != 4;
    wrong += b.bytes() != 5;
    wrong += size_of(3L) != 2 * sizeof(long);
    return wrong;
}
