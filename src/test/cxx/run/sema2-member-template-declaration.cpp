/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.mem]/1: member function templates declared without a body, used
   unevaluated; static and not */
struct S {
    template<class T> static char test(T *);
    template<class T> int size(T x);
};
template<class U> struct V {
    template<class T> static long probe(T);
};
int main() {
    S s;
    int *p = nullptr;
    return sizeof(S::test(p)) == 1 && sizeof(s.size(1)) == sizeof(int) &&
                   sizeof(V<int>::probe(1)) == sizeof(long)
               ? 0 : 1;
}
