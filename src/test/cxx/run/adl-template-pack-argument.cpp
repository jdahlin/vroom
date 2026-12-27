/* [basic.lookup.argdep], [temp.variadic]/5: a call with a pack expansion among
   its arguments looks its name up in the associated namespaces, which declare
   function templates only (dragonbox's make_policy_holder(list{}, policies...)) */
namespace policy
{
struct tag {
    int value;
};
template <class... P> struct list {
};
template <class L, class... P> constexpr int count(L, P...) { return sizeof...(P); }
int sum(tag t) { return t.value; }
template <class... P> int sum(tag t, P... p) { return t.value + sum(p...); }
int plain(tag t, ...) { return t.value; }
template <class T> struct holder {
    static constexpr int id = sizeof(T);
};
template <class L, class... P> constexpr holder<char[1 + sizeof...(P)]> make(L, P...) { return {}; }
} // namespace policy

template <class... P> int counted(P... p) { return count(policy::list<int, char>{}, p...); }
template <class... P> int summed(P... p) { return sum(p...); }
template <class... P> int plainly(P... p) { return plain(policy::tag{4}, p...); }
template <class... P> int held(P... p)
{
    using made = decltype(make(policy::list<int>{}, p...));
    return made::id;
}

int main()
{
    if (counted() != 0 || counted(1, 'c') != 2)
        return 1;
    if (summed(policy::tag{1}, policy::tag{2}, policy::tag{3}) != 6)
        return 2;
    if (plainly() != 4 || plainly(1, 2) != 4)
        return 3;
    if (held() != 1 || held(1, 2) != 3)
        return 4;
    return 0;
}
