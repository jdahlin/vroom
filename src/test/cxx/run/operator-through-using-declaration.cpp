/* cxx-run-flags: -std=c++20 */
/* [namespace.udecl]/19: a member operator named by a using-declaration has the using-declaration's access, called as an
   operator too */
struct Operand {
};
template <class D> struct Base {
  protected:
    template <class O> int operator=(const O &) { return 1; }
    int operator+(Operand) { return 2; }
    int operator-() { return 3; }
    int operator[](int i) { return i; }
};
template <class T> struct Map : Base<Map<T>> {
    using Super = Base<Map<T>>;
    using Super::operator=;
    using Super::operator+;
    using Super::operator-;
    using Super::operator[];
    Map &operator=(const Map &) = default;
};
int main()
{
    Map<int> m;
    int assigned = m = Operand();
    return assigned != 1 || m + Operand() != 2 || -m != 3 || m[4] != 4 || m.operator=(Operand()) != 1;
}
