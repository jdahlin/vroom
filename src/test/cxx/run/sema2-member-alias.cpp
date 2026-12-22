/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.mem], [temp.alias]: a member alias template, of a class and of a
   class template, whose type-id names the class's parameter and its own */
template<class A, class B> struct Pair { A a; B b; };
struct S {
    template<class T> using ptr = T *;
};
template<class O> struct C {
    template<class T> using with = Pair<O, T>;
    template<class T> using same = T;
    with<long> member;
};
int main() {
    int x = 3;
    S::ptr<int> p = &x;
    C<char> c;
    c.member.a = 1;
    c.member.b = 2;
    C<char>::with<int> w;
    w.b = 4;
    C<int>::same<short> s = 5;
    return *p + c.member.a + int(c.member.b) + w.b + s == 15 &&
                   sizeof c.member == 2 * sizeof(long)
               ? 0 : 1;
}
