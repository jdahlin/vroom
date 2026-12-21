/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.expl.spec] explicit specializations: of a class template
   (its own members in place of the template's), of a function template
   named by a template-id and deduced from its declaration
   ([temp.deduct.decl]); an unspecialized argument still instantiates the
   template.  The exit status is the number of wrong values */
template <class T> struct Traits {
    static int size() { return 0; }
    int tag() const { return 1; }
};
template <> struct Traits<char> {
    int tag() const { return 2; }
    int extra() const { return 40; }
};
template <class T> T twice(T x) { return x + x; }
template <> int twice<int>(int x) { return x * 3; }
template <> long twice(long x) { return x * 4; }
int main() {
    int wrong = 0;
    Traits<int> a;
    Traits<char> c;
    wrong += a.tag() != 1;
    wrong += c.tag() != 2;
    wrong += c.extra() != 40;
    wrong += twice(5) != 15;
    wrong += twice(5L) != 20;
    wrong += twice(1.5) != 3.0;
    return wrong;
}
