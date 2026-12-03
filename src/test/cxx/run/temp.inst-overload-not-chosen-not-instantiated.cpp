// [basic.def.odr]/4, [temp.inst]/4: naming a class template
// specialization's overloaded static member function in a call uses only
// the overload chosen; the other's definition is not instantiated, so its
// call of a constructor deleted for these arguments is no error (LLVM's
// df_iterator<..., ExtStorage = true>::end(G), whose df_iterator() is
// deleted by the base's reference member, beside end(G, S)).

template <class Set, bool Ext> struct storage { Set Visited; };
template <class Set> struct storage<Set, true> {
    storage(Set &s) : Visited(s) {}
    Set &Visited;
};
template <class Set, bool Ext = false> struct iter : storage<Set, Ext> {
    int n = 0;
    iter() = default;
    iter(Set &s) : storage<Set, Ext>(s) {}
    static iter end(int) { return iter(); }
    static iter end(int, Set &s) { return iter(s); }
};
int main() {
    int s = 3;
    iter<int, true> e = iter<int, true>::end(0, s);
    iter<int> f = iter<int>::end(0);
    return e.n + f.n;
}
