/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.expl.spec]: explicit specializations declared without a
   definition, one defined later */
template<class T> struct S { static int of() { return 1; } };
template<> struct S<char>;
template<> struct S<long>;
template<> struct S<long>;
S<char> *p;
/* a GNU attribute after a class template's class-specifier */
template<class T> struct Old {} __attribute__((deprecated));
template<> struct S<long> { static int of() { return 2; } };
int main() { return S<int>::of() + S<long>::of() == 3 && !p ? 0 : 1; }
