/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.dep.expr]/3.1, [over.sub]: a subscript of the current instantiation
// whose operator[]s take a dependent type is chosen at instantiation
template<class A> struct S {
    using size_type = typename A::size_type;
    int d[4];
    int operator[](size_type n) const { return d[n] + 100; }
    int operator[](size_type n) { return d[n]; }
    int second() { return (*this)[1]; }
    int second() const { return (*this)[1]; }
};
struct A0 { using size_type = unsigned long; };
int main()
{
    S<A0> s{{5, 6, 7, 8}};
    const S<A0> &c = s;
    return s.second() == 6 && c.second() == 106 ? 0 : 1;
}
