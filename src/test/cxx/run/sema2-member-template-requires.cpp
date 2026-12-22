/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.constr.decl]/3: a member function template's trailing
   requires-clause chooses among its overloads */
struct S {
    template<class T> int f(T) requires (sizeof(T) == 1) { return 1; }
    template<class T> int f(T) requires (sizeof(T) != 1) { return 2; }
};
int main() {
    S s;
    return s.f('a') == 1 && s.f(1) == 2 ? 0 : 1;
}
