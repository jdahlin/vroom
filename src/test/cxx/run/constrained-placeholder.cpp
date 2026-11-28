// [dcl.spec.auto]/1, [temp.param]/4: a placeholder's type-constraint may be
// qualified and have template arguments: C<A...> auto is C<T, A...> for the
// deduced T ([dcl.type.auto.deduct]/6).
namespace n {
template <class T, class U> concept Same = __is_same(T, U);
}

int main()
{
    int val = 2;
    n::Same<int &> decltype(auto) r = (val);
    n::Same<int> auto v = val;
    r = 5;
    return val == 5 && v == 2 ? 0 : 1;
}
