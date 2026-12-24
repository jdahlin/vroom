/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.mptr], [temp.inst]/2: the class a pointer to member names is instantiated where a conversion asks for its bases ([conv.mem]/2, [expr.static.cast]/12), not where it is named */
template <class T> struct Bad {
    typename T::none y;
    int m;
};
int Bad<int>::*named;
void parameter(int (Bad<char>::*)(long));
using Named = long Bad<long>::*;

struct B {
    int b;
    int f() { return b + 1; }
};
template <class T> struct D : B {
    int d;
};
template <class T> using Member = int D<T>::*;
template <class T> using Function = int (D<T>::*)();
int B::*of_base = &B::b;
Member<int> converted = of_base;
int D<short>::*written = of_base;
Function<char> function = &B::f;
int B::*back = static_cast<int B::*>(static_cast<Member<long>>(nullptr));
int chosen(Member<float>) { return 1; }
int chosen(...) { return 2; }
template <class T> int access(D<T> *p, Member<T> m) { return p->*m; }
bool same(Member<double> m) { return m == of_base; }
int main() {
    D<int> i;
    i.b = 4;
    i.d = 5;
    if (i.*converted != 4 || access<int>(&i, &D<int>::d) != 5)
        return 1;
    D<short> s;
    s.b = 6;
    if (s.*written != 6 || s.*of_base != 6)
        return 2;
    D<char> c;
    c.b = 7;
    if ((c.*function)() != 8)
        return 3;
    if (back != nullptr || named != nullptr || chosen(of_base) != 1)
        return 4;
    if (!same(of_base) || same(nullptr))
        return 5;
    return 0;
}
