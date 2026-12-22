/* cxx-run-flags: -std=c++20 -fsema2 */
/* [over.load]/1: a member function declared after a member function
   template of its name overloads it */
struct S {
    template<class T> int f(T, T, int) { return 1; }
    int f(int) { return 2; }
    int f(long, long) { return 3; }
};
int main() {
    S s;
    return s.f(1, 2, 3) == 1 && s.f(1) == 2 && s.f(1L, 2L) == 3 ? 0 : 1;
}
